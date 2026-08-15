#pragma once

#include <mqtt/async_client.h>

#include "agent_config.hpp"

namespace greenseer {

// MQTT 连接生命周期与上报/命令收发（paho-mqtt-cpp async_client）。
// Start() 返回 false 表示首次连接失败，由调用方重试；连接建立后的断线
// 由 async_client 的 automatic_reconnect 自动重连（重连后重新订阅命令主题）。
class MqttPublisher {
 public:
  explicit MqttPublisher(const AgentConfig &config);

  bool Start();
  void Stop();

  void PublishStatusReport(const ServerStatusReport &report);
  void PublishCpuReport(double usage);
  void PublishMemoryReport(uint64_t total_bytes, uint64_t used_bytes);
  void PublishDiskReport(uint64_t total_bytes, uint64_t used_bytes);

  // 命令通路：收到 ServerMqttRequest 时回调（paho 回调线程，应只入队）
  void SetCommandHandler(std::function<void(ServerMqttRequest)> handler);
  void PublishCommandResponse(const ServerMqttResponse &response);

 private:
  std::string ReportTopic(std::string_view kind) const;
  std::string RequestTopic() const;
  std::string ResponseTopic() const;
  void Publish(const std::string &topic,
               const google::protobuf::Message &payload);
  void Publish(const std::string &topic,
               const google::protobuf::Message &payload, int qos, bool retain);

  std::string broker_host_;
  int broker_port_;
  std::string agent_ip_;
  std::string site_id_;
  std::string server_id_;
  std::unique_ptr<mqtt::async_client> client_;
  std::function<void(ServerMqttRequest)> command_handler_;

  // 最近一次状态上报，重连成功后立即补发，让 retained 状态快速恢复
  std::mutex status_mutex_;
  ServerStatusReport last_status_;
};

}  // namespace greenseer
