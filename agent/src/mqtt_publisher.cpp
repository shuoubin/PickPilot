#include "mqtt_publisher.hpp"

#include <unistd.h>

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

}  // namespace

MqttPublisher::MqttPublisher(std::string broker_host, int broker_port,
                             std::string agent_ip, std::string site_id,
                             std::string server_id)
    : broker_host_(std::move(broker_host)),
      broker_port_(broker_port),
      agent_ip_(std::move(agent_ip)),
      site_id_(std::move(site_id)),
      server_id_(std::move(server_id)) {}

std::string MqttPublisher::ReportTopic(std::string_view kind) const {
  return absl::StrFormat("/greenseer/v1/%s/server/%s/report/%s", site_id_,
                         server_id_, kind);
}

std::string MqttPublisher::RequestTopic() const {
  return absl::StrFormat("/greenseer/v1/%s/server/%s/request", site_id_,
                         server_id_);
}

std::string MqttPublisher::ResponseTopic() const {
  return absl::StrFormat("/greenseer/v1/%s/server/%s/response", site_id_,
                         server_id_);
}

void MqttPublisher::Publish(const std::string &topic,
                            const google::protobuf::Message &payload) {
  std::string bytes;
  if (!payload.SerializeToString(&bytes)) {
    LOG(ERROR) << "SerializeToString failed for topic: " << topic;
    return;
  }
  try {
    auto message =
        mqtt::make_message(topic, bytes.data(), bytes.size(), kQos0, kRetain);
    client_->publish(message);
  } catch (const mqtt::exception &e) {
    LOG(ERROR) << "MQTT publish failed: " << e.what();
  }
}

bool MqttPublisher::Start() {
  const std::string server_uri =
      absl::StrFormat("tcp://%s:%d", broker_host_, broker_port_);
  const std::string client_id =
      absl::StrFormat("agent-%s-%d", agent_ip_, static_cast<int>(::getpid()));

  client_ = std::make_unique<mqtt::async_client>(server_uri, client_id);

  // Last Will：断线（非正常 DISCONNECT）时由 broker 自动发布 OFFLINE
  const auto offline_report = MakeOfflineReport(agent_ip_);
  std::string offline_bytes;
  if (!offline_report.SerializeToString(&offline_bytes)) {
    LOG(ERROR) << "SerializeToString failed for will message";
    return false;
  }
  mqtt::will_options will(ReportTopic("status"), offline_bytes, kQos0, kRetain);

  mqtt::connect_options_builder builder;
  builder.clean_session(true).will(will).automatic_reconnect(
      std::chrono::milliseconds(3000), std::chrono::seconds(1200));
  const auto options = builder.finalize();

  client_->set_connected_handler([this](const std::string & /*cause*/) {
    {
      std::lock_guard lock(status_mutex_);
      if (!last_status_.ip().empty()) {
        Publish(ReportTopic("status"), last_status_);
      }
    }
    // clean_session 重连后订阅丢失，必须重新订阅命令主题
    try {
      client_->subscribe(RequestTopic(), 1);
    } catch (const mqtt::exception &e) {
      LOG(ERROR) << "MQTT subscribe failed: " << e.what();
    }
  });

  client_->set_message_callback([this](mqtt::const_message_ptr message) {
    if (message->get_topic() != RequestTopic()) {
      return;
    }
    ServerMqttRequest request;
    if (!request.ParseFromString(message->to_string())) {
      LOG(WARNING) << "Failed to parse MQTT command";
      return;
    }
    if (command_handler_) {
      command_handler_(std::move(request));
    }
  });

  try {
    auto token = client_->connect(options);
    token->wait_for(std::chrono::seconds(10));
    if (token->get_return_code() != 0) {
      LOG(ERROR) << "MQTT connect failed, return code: "
                 << token->get_return_code();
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
  try {
    client_->disconnect()->wait_for(std::chrono::seconds(5));
  } catch (const mqtt::exception &e) {
    LOG(WARNING) << "MQTT disconnect failed: " << e.what();
  }
}

void MqttPublisher::PublishStatusReport(const ServerStatusReport &report) {
  {
    std::lock_guard lock(status_mutex_);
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

void MqttPublisher::PublishMemoryReport(uint64_t total_bytes,
                                        uint64_t used_bytes) {
  ServerReport envelope;
  auto *report = envelope.mutable_memory_report();
  report->set_total_bytes(total_bytes);
  report->set_used_bytes(used_bytes);
  Publish(ReportTopic("memory"), envelope);
}

void MqttPublisher::PublishDiskReport(uint64_t total_bytes,
                                      uint64_t used_bytes) {
  ServerReport envelope;
  auto *report = envelope.mutable_disk_report();
  report->set_total_bytes(total_bytes);
  report->set_used_bytes(used_bytes);
  Publish(ReportTopic("disk"), envelope);
}

void MqttPublisher::SetCommandHandler(
    std::function<void(ServerMqttRequest)> handler) {
  command_handler_ = std::move(handler);
}

void MqttPublisher::PublishCommandResponse(const ServerMqttResponse &response) {
  std::string bytes;
  if (!response.SerializeToString(&bytes)) {
    LOG(ERROR) << "SerializeToString failed for command response";
    return;
  }
  try {
    auto message = mqtt::make_message(ResponseTopic(), bytes.data(),
                                      bytes.size(), 1, false);
    client_->publish(message);
  } catch (const mqtt::exception &e) {
    LOG(ERROR) << "MQTT command response publish failed: " << e.what();
  }
}

}  // namespace greenseer
