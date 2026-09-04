#include "mqtt_publisher.hpp"

#include <absl/log/log.h>
#include <absl/strings/str_format.h>
#include <google/protobuf/message.h>
#include <mqtt/connect_options.h>
#include <mqtt/exception.h>
#include <mqtt/message.h>
#include <mqtt/will_options.h>
#include <unistd.h>

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <random>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

#include "agent_config.hpp"
#include "docker/container_util.hpp"
#include "mqtt/mqtt_util.hpp"
#include "mqtt/topic_util.hpp"
#include "server_mqtt.pb.h"
#include "server_status_mqtt.pb.h"
#include "server_util.pb.h"

namespace greenseer {

namespace {

constexpr int kQos0 = 0;
constexpr bool kRetain = true;

ServerReport MakeOfflineReport(const std::string &agent_ip) {
  ServerReport report;
  auto *info = report.mutable_server_info();
  info->set_ip(agent_ip);
  info->set_status(SERVER_STATE_OFFLINE);
  return report;
}

// 工位/容器命令（51-55、61-63）按工位主题路由（例外：create_workstation 由
// 后端按 server 主题下发），主机级命令按 server_id 主题路由；跨路由的命令
// 直接丢弃，防止契约违规静默误执行。
bool IsWorkstationCommand(ServerMqttRequest::PayloadCase payload_case) {
  switch (payload_case) {
    case ServerMqttRequest::kCreateContainerMqtt:
    case ServerMqttRequest::kStartContainerMqtt:
    case ServerMqttRequest::kStopContainerMqtt:
    case ServerMqttRequest::kRestartContainerMqtt:
    case ServerMqttRequest::kRemoveContainerMqtt:
    case ServerMqttRequest::kCreateWorkstationMqtt:
    case ServerMqttRequest::kDeleteWorkstationMqtt:
    case ServerMqttRequest::kUpdateNecessi:
      return true;
    default:
      return false;
  }
}

}  // namespace

MqttPublisher::MqttPublisher(const AgentConfig &config)
    : broker_host_(config.mqtt_broker_host),
      broker_port_(config.mqtt_broker_port),
      agent_ip_(config.agent_ip),
      site_id_(config.site_id),
      server_id_(config.server_id) {}

std::string MqttPublisher::ReportTopic(std::string_view kind) const {
  return net::mqtt::ServerReportTopic(site_id_, server_id_, kind);
}

std::string MqttPublisher::RequestTopic() const {
  return net::mqtt::ServerRequestTopic(site_id_, server_id_);
}

std::string MqttPublisher::ResponseTopic() const {
  return net::mqtt::ServerResponseTopic(site_id_, server_id_);
}

void MqttPublisher::Publish(const std::string &topic,
                            const google::protobuf::Message &payload) {
  Publish(topic, payload, kQos0, kRetain);
}

void MqttPublisher::Publish(const std::string &topic,
                            const google::protobuf::Message &payload, int qos,
                            bool retain) {
  std::string bytes;
  if (!payload.SerializeToString(&bytes)) {
    LOG(ERROR) << "SerializeToString failed for topic: " << topic;
    return;
  }
  try {
    auto message =
        mqtt::make_message(topic, bytes.data(), bytes.size(), qos, retain);
    client_->publish(message);
  } catch (const mqtt::exception &e) {
    LOG(ERROR) << "MQTT publish failed: " << e.what();
  }
}

bool MqttPublisher::Start() {
  const std::string server_uri =
      net::mqtt::BrokerUri(broker_host_, broker_port_);
  // client_id 带随机后缀：容器化部署时 PID 恒为 1，自更新交接窗口内新旧
  // agent 同 ip 同 pid 会导致 broker 按 client_id 踢掉旧连接、成功回复
  // 丢失（后端 600s 超时）；随机后缀保证交接窗口内两连接并存。
  // 前缀带 site_id/server_id：各场地同一套 IP 模板，跨场地同 IP 时
  // broker 侧日志仍可按 client_id 区分 agent
  std::random_device random_device;
  const std::string client_id =
      absl::StrFormat("agent-%s-%s-%s-%d-%04x", site_id_, server_id_, agent_ip_,
                      static_cast<int>(::getpid()), random_device() & 0xFFFF);

  client_ = std::make_unique<mqtt::async_client>(server_uri, client_id);

  // Last Will：断线（非正常 DISCONNECT）时由 broker 自动发布 OFFLINE
  const auto offline_report = MakeOfflineReport(agent_ip_);
  std::string offline_bytes;
  if (!offline_report.SerializeToString(&offline_bytes)) {
    LOG(ERROR) << "SerializeToString failed for will message";
    return false;
  }
  const mqtt::will_options will(ReportTopic("status"), offline_bytes, kQos0,
                                kRetain);

  mqtt::connect_options_builder builder;
  builder.clean_session(true).will(will).automatic_reconnect(
      net::mqtt::kReconnectInitialDelay, net::mqtt::kReconnectMaxDelay);
  const auto options = builder.finalize();

  client_->set_connected_handler([this](const std::string & /*cause*/) {
    {
      const std::lock_guard lock(status_mutex_);
      if (!last_status_.ip().empty()) {
        Publish(ReportTopic("status"), last_status_);
      }
    }
    // clean_session 重连后订阅全丢：经 provider 重读托管工位 id（断线期间
    // keepalived notify 可能已变更 VIP，不缓存），全量重订阅命令主题
    const std::vector<std::string> hosted_workstation_ids =
        hosted_workstation_provider_ ? hosted_workstation_provider_()
                                     : std::vector<std::string>{};
    try {
      const std::lock_guard lock(subscription_mutex_);
      subscribed_topics_.clear();
      client_->subscribe(RequestTopic(), 1);
      subscribed_topics_.insert(RequestTopic());
      for (const auto &workstation_id : hosted_workstation_ids) {
        const std::string topic =
            net::mqtt::ServerRequestTopic(site_id_, workstation_id);
        client_->subscribe(topic, 1);
        subscribed_topics_.insert(topic);
      }
    } catch (const mqtt::exception &e) {
      LOG(ERROR) << "MQTT subscribe failed: " << e.what();
    }
  });

  client_->set_message_callback([this](mqtt::const_message_ptr message) {
    const std::string &topic = message->get_topic();
    std::string response_topic;
    const bool from_server_topic = topic == RequestTopic();
    if (from_server_topic) {
      response_topic = ResponseTopic();
    } else {
      const auto target = net::mqtt::ServerRequestTopicTarget(topic);
      {
        const std::lock_guard lock(subscription_mutex_);
        // 未订阅/已退订主题的在途消息（订阅对账竞态）直接丢弃
        if (!target || subscribed_topics_.count(topic) == 0) {
          LOG(WARNING) << "Dropping MQTT command from unknown/unsubscribed "
                          "topic: "
                       << topic;
          return;
        }
      }
      response_topic = net::mqtt::ServerResponseTopic(site_id_, *target);
    }

    ServerMqttRequest request;
    if (!request.ParseFromString(message->to_string())) {
      LOG(WARNING) << "Failed to parse MQTT command";
      return;
    }

    // 防御性校验：server_id 主题只接受主机级命令 + 创建工位（后端按 server
    // 主题下发创建）；工位主题只接受工位/容器命令（create_workstation 除外，
    // 它不属于工位主题）。跨路由的命令直接丢弃，防止契约违规静默误执行。
    if (from_server_topic) {
      if (IsWorkstationCommand(request.payload_case()) &&
          request.payload_case() != ServerMqttRequest::kCreateWorkstationMqtt) {
        LOG(WARNING) << "Dropping MQTT workstation command on server topic: "
                     << topic << ", payload_case=" << request.payload_case();
        return;
      }
    } else if (!IsWorkstationCommand(request.payload_case()) ||
               request.payload_case() ==
                   ServerMqttRequest::kCreateWorkstationMqtt) {
      LOG(WARNING) << "Dropping MQTT command with mismatched route: topic="
                   << topic << ", payload_case=" << request.payload_case();
      return;
    }

    if (command_handler_) {
      command_handler_(std::move(request), std::move(response_topic));
    }
  });

  try {
    auto token = client_->connect(options);
    token->wait_for(std::chrono::seconds(10));
    if (token->get_return_code() != 0) {
      LOG(ERROR) << "MQTT connect failed, site_id: " << site_id_
                 << ", server_id: " << server_id_
                 << ", return code: " << token->get_return_code();
      return false;
    }
  } catch (const mqtt::exception &e) {
    LOG(ERROR) << "MQTT connect failed: " << e.what();
    return false;
  }

  LOG(INFO) << "MQTT connected to " << server_uri
            << ", client_id: " << client_id;
  return true;
}

void MqttPublisher::Stop() {
  if (!client_) {
    return;
  }
  // 显式发布 OFFLINE：SIGTERM 干净断线不会触发 LWT，容器重启也要让
  // 订阅端立即看到 OFFLINE
  Publish(ReportTopic("status"), MakeOfflineReport(agent_ip_));
  // 干净停机时清空保留的容器上报，避免订阅端/后连客户端拿到过期容器列表
  PublishContainerStatusReport({});
  try {
    client_->disconnect()->wait_for(std::chrono::seconds(5));
  } catch (const mqtt::exception &e) {
    LOG(WARNING) << "MQTT disconnect failed: " << e.what();
  }
}

void MqttPublisher::SyncSubscriptions(
    const std::vector<std::string> &hosted_workstation_ids) {
  if (!client_) {
    return;
  }
  std::unordered_set<std::string> expected;
  expected.insert(RequestTopic());
  for (const auto &workstation_id : hosted_workstation_ids) {
    expected.insert(net::mqtt::ServerRequestTopic(site_id_, workstation_id));
  }

  std::vector<std::string> to_add;
  std::vector<std::string> to_remove;
  {
    const std::lock_guard lock(subscription_mutex_);
    for (const auto &topic : expected) {
      if (subscribed_topics_.count(topic) == 0) {
        to_add.push_back(topic);
      }
    }
    for (const auto &topic : subscribed_topics_) {
      if (expected.count(topic) == 0) {
        to_remove.push_back(topic);
      }
    }
  }

  // 集合只在 subscribe/unsubscribe 成功后更新：失败由下周期对账重试，
  // 避免集合与实际订阅状态不一致导致永不复试
  for (const auto &topic : to_add) {
    try {
      client_->subscribe(topic, 1);
      const std::lock_guard lock(subscription_mutex_);
      subscribed_topics_.insert(topic);
    } catch (const mqtt::exception &e) {
      LOG(ERROR) << "MQTT subscribe failed: " << topic << ": " << e.what();
    }
  }
  for (const auto &topic : to_remove) {
    try {
      client_->unsubscribe(topic);
      const std::lock_guard lock(subscription_mutex_);
      subscribed_topics_.erase(topic);
    } catch (const mqtt::exception &e) {
      LOG(ERROR) << "MQTT unsubscribe failed: " << topic << ": " << e.what();
    }
  }

  if (!to_add.empty() || !to_remove.empty()) {
    LOG(INFO) << "Command subscriptions reconciled: +" << to_add.size() << " -"
              << to_remove.size();
  }
}

void MqttPublisher::PublishStatusReport(const ServerStatusReport &report) {
  {
    const std::lock_guard lock(status_mutex_);
    last_status_ = report;
  }
  ServerReport envelope;
  *envelope.mutable_server_info() = report;
  Publish(ReportTopic("status"), envelope);
}

void MqttPublisher::PublishCpuReport(double usage) {
  ServerReport envelope;
  envelope.mutable_cpu_report()->set_usage(usage);
  Publish(ReportTopic("cpu"), envelope);
}

// total/used 与 proto 字段一一对应，调用点传具名局部变量
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void MqttPublisher::PublishMemoryReport(uint64_t total_bytes,
                                        uint64_t used_bytes) {
  ServerReport envelope;
  auto *report = envelope.mutable_memory_report();
  report->set_total_bytes(total_bytes);
  report->set_used_bytes(used_bytes);
  Publish(ReportTopic("memory"), envelope);
}

// total/used 与 proto 字段一一对应，调用点传具名局部变量
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void MqttPublisher::PublishDiskReport(uint64_t total_bytes,
                                      uint64_t used_bytes) {
  ServerReport envelope;
  auto *report = envelope.mutable_disk_report();
  report->set_total_bytes(total_bytes);
  report->set_used_bytes(used_bytes);
  Publish(ReportTopic("disk"), envelope);
}

void MqttPublisher::PublishContainerStatusReport(
    const std::vector<greenseer::NecessiContainer> &containers) {
  ServerReport envelope;
  auto *container_report = envelope.mutable_containers_report();
  for (const auto &container : containers) {
    auto *info = container_report->add_containers();
    info->set_name(container.name);
    info->set_status(static_cast<int32_t>(container.status));
    info->set_cpu_percent(container.cpu_percent);
    info->set_memory_used_bytes(container.memory_used_bytes);
    info->set_memory_limit_bytes(container.memory_limit_bytes);
  }
  Publish(ReportTopic("containers"), envelope);
}

void MqttPublisher::SetCommandHandler(
    std::function<void(ServerMqttRequest, std::string response_topic)>
        handler) {
  command_handler_ = std::move(handler);
}

void MqttPublisher::SetHostedWorkstationProvider(
    std::function<std::vector<std::string>()> provider) {
  hosted_workstation_provider_ = std::move(provider);
}

void MqttPublisher::PublishCommandResponse(const std::string &topic,
                                           const ServerMqttResponse &response) {
  // 命令响应 QoS1、不保留（backend 的 pending 按 request_id 关联）
  Publish(topic, response, 1, false);
}

}  // namespace greenseer
