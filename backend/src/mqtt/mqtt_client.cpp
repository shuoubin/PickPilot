#include "mqtt_client.hpp"

#include <absl/log/log.h>
#include <absl/strings/str_format.h>
#include <mqtt/async_client.h>
#include <mqtt/connect_options.h>
#include <mqtt/exception.h>
#include <mqtt/message.h>
#include <unistd.h>

#include <chrono>
#include <cstdint>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>

#include "mqtt/mqtt_util.hpp"
#include "mqtt/topic_util.hpp"
#include "server_mqtt.pb.h"

namespace greenseer {

namespace {

constexpr int kQos1 = 1;

}  // namespace

MqttClient::MqttClient(std::string broker_host, int broker_port)
    : broker_host_(std::move(broker_host)), broker_port_(broker_port) {}

void MqttClient::OnMessage(mqtt::const_message_ptr message) {
  // 只订阅了响应主题，无需按 topic 过滤
  ServerMqttResponse response;
  if (!response.ParseFromString(message->to_string())) {
    LOG(WARNING) << "Failed to parse MQTT response from topic: "
                 << message->get_topic();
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
      try {
        client_->subscribe(std::string(net::mqtt::kServerResponseTopicFilter),
                           kQos1);
      } catch (const mqtt::exception &e) {
        LOG(ERROR) << "MQTT subscribe failed: " << e.what();
      }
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
    ServerMqttRequest &request, std::chrono::milliseconds timeout) {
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

  if (future.wait_for(timeout) != std::future_status::ready) {
    LOG(WARNING) << "MQTT request timeout for topic: " << topic
                 << ", request_id: " << header->request_id();
    return std::nullopt;
  }

  guard.Disable();
  auto response = future.get();
  return std::make_optional<ServerMqttResponse>(std::move(response.msg));
}

}  // namespace greenseer
