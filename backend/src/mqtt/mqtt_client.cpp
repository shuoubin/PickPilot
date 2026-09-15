#include "mqtt_client.hpp"

#include <absl/log/log.h>
#include <absl/strings/str_format.h>
#include <mqtt/async_client.h>
#include <mqtt/connect_options.h>
#include <mqtt/exception.h>
#include <mqtt/message.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

#include "mqtt/mqtt_util.hpp"
#include "mqtt/topic_util.hpp"
#include "server_mqtt.pb.h"
#include "server_status_mqtt.pb.h"

namespace greenseer {

namespace {

constexpr int kQos1 = 1;
constexpr int kQos0 = 0;

}  // namespace

MqttClient::MqttClient(std::string broker_host, int broker_port)
    : broker_host_(std::move(broker_host)), broker_port_(broker_port) {}

void MqttClient::OnMessage(mqtt::const_message_ptr message) {
  const std::string topic = message->get_topic();
  // 报告主题：解析校验后交给转发钩子（ReportWsApi::Broadcast，
  // 内部加锁并 dispatch 到 asio io 线程，paho 回调线程安全）。
  // 资源上报频率高（cpu/memory/disk 每 3s），解析成功不打日志避免刷屏。
  if (net::mqtt::IsServerReportTopic(topic)) {
    ServerReport report;
    if (!report.ParseFromString(message->to_string())) {
      LOG(WARNING) << "Failed to parse MQTT report from topic: " << topic;
      return;
    }
    if (report_handler_) {
      report_handler_(topic, report);
    }
    return;
  }
  // 其余主题按响应处理（当前仅订阅了响应与报告两类过滤器）
  ServerMqttResponse response;
  if (!response.ParseFromString(message->to_string())) {
    LOG(WARNING) << "Failed to parse MQTT response from topic: " << topic;
    return;
  }
  MqttPendingResponse pending{std::move(response)};
  pending_.SetReply(pending);
}

void MqttClient::Start() {
  if (running_.exchange(true)) {
    return;
  }
  connect_thread_ = std::thread([this] {
    const std::string server_uri =
        net::mqtt::BrokerUri(broker_host_, broker_port_);
    const std::string client_id =
        absl::StrFormat("robot-manager-%d", static_cast<int>(::getpid()));

    client_ = std::make_unique<mqtt::async_client>(server_uri, client_id);

    mqtt::connect_options_builder builder;
    builder.clean_session(true).automatic_reconnect(
        net::mqtt::kReconnectInitialDelay, net::mqtt::kReconnectMaxDelay);
    const auto options = builder.finalize();

    // 重连后（clean_session）订阅会丢失，必须重新订阅
    client_->set_connected_handler([this](const std::string & /*cause*/) {
      // 响应主题 QoS1（agent 命令响应发布 QoS1）；
      // 报告主题 QoS0（agent 上报发布 QoS0 + retain）
      const auto subscribe_filter = [this](std::string_view filter, int qos) {
        try {
          client_->subscribe(std::string(filter), qos);
        } catch (const mqtt::exception &e) {
          LOG(ERROR) << "MQTT subscribe failed: " << e.what();
        }
      };
      subscribe_filter(net::mqtt::kServerResponseTopicFilter, kQos1);
      subscribe_filter(net::mqtt::kServerReportTopicFilter, kQos0);
    });

    client_->set_message_callback([this](mqtt::const_message_ptr message) {
      OnMessage(std::move(message));
    });

    while (running_) {
      try {
        auto token = client_->connect(options);
        token->wait_for(std::chrono::seconds(10));
        if (token->get_return_code() != 0) {
          LOG(WARNING) << "MQTT connect failed, return code: "
                       << token->get_return_code();
          std::this_thread::sleep_for(std::chrono::seconds(5));
          continue;
        }
        LOG(INFO) << "MQTT connected to " << server_uri
                  << ", client_id: " << client_id;
        return;
      } catch (const mqtt::exception &e) {
        LOG(WARNING) << "MQTT connect failed: " << e.what();
        std::this_thread::sleep_for(std::chrono::seconds(5));
      }
    }
  });
}

void MqttClient::Stop() {
  if (!running_.exchange(false)) {
    return;
  }
  pending_.Cancel();
  if (client_) {
    try {
      client_->disconnect()->wait_for(std::chrono::seconds(5));
    } catch (const mqtt::exception &e) {
      LOG(WARNING) << "MQTT disconnect failed: " << e.what();
    }
  }
  if (connect_thread_.joinable()) {
    connect_thread_.join();
  }
}

std::optional<ServerMqttResponse> MqttClient::Request(
    const std::string &site_id, const std::string &target,
    ServerMqttRequest &request, std::chrono::milliseconds timeout,
    const std::shared_ptr<std::atomic<bool>> &cancel_flag) {
  if (!client_ || !client_->is_connected()) {
    LOG(WARNING) << "MQTT client not connected, reject request to target "
                 << target;
    return std::nullopt;
  }

  auto *header = request.mutable_header();
  header->set_request_id(pending_.NextId());
  header->set_timestamp(static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::seconds>(
          std::chrono::system_clock::now().time_since_epoch())
          .count()));

  const std::string topic = net::mqtt::ServerRequestTopic(site_id, target);

  auto future = pending_.AsyncWaitForReply(header->request_id());
  auto guard = pending_.MakeCancelGuard(header->request_id());

  std::string bytes;
  if (!request.SerializeToString(&bytes)) {
    LOG(ERROR) << "SerializeToString failed for MQTT request";
    return std::nullopt;
  }
  try {
    auto message =
        mqtt::make_message(topic, bytes.data(), bytes.size(), kQos1, false);
    client_->publish(message);
  } catch (const mqtt::exception &e) {
    LOG(ERROR) << "MQTT publish failed: " << e.what();
    return std::nullopt;
  }

  // 切片轮询等待：支持 cancel_flag 在超时前中断（批量任务终止）。
  // 取消时主动清理 pending 登记；CancelGuard 析构的再取消幂等无副作用
  constexpr auto kCancelPollInterval = std::chrono::milliseconds(200);
  const auto deadline = std::chrono::steady_clock::now() + timeout;
  while (true) {
    const auto status = future.wait_for(kCancelPollInterval);
    if (status == std::future_status::ready) {
      break;
    }
    if (cancel_flag && *cancel_flag) {
      LOG(INFO) << "MQTT request cancelled for topic: " << topic
                << ", request_id: " << header->request_id();
      pending_.Cancel(header->request_id());
      return std::nullopt;
    }
    if (std::chrono::steady_clock::now() >= deadline) {
      LOG(WARNING) << "MQTT request timeout for topic: " << topic
                   << ", request_id: " << header->request_id();
      return std::nullopt;
    }
  }

  guard.Disable();
  auto response = future.get();
  return std::make_optional<ServerMqttResponse>(std::move(response.msg));
}

}  // namespace greenseer
