#pragma once

#include <mqtt/async_client.h>

namespace greenseer {

// MQTT 连接生命周期与上报发布（paho-mqtt-cpp async_client）。
// Start() 返回 false 表示首次连接失败，由调用方重试；连接建立后的断线
// 由 async_client 的 automatic_reconnect 自动重连。
class MqttPublisher {
 public:
  MqttPublisher(std::string broker_host, int broker_port, std::string agent_ip,
                std::string site_id, std::string server_id);

  bool Start();
  void Stop();

  void PublishStatusReport(const ServerStatusReport &report);
  void PublishCpuReport(double usage);
  void PublishMemoryReport(uint64_t total_bytes, uint64_t used_bytes);
  void PublishDiskReport(uint64_t total_bytes, uint64_t used_bytes);

 private:
  std::string ReportTopic(std::string_view kind) const;
  void Publish(const std::string &topic,
               const google::protobuf::Message &payload);

  std::string broker_host_;
  int broker_port_;
  std::string agent_ip_;
  std::string site_id_;
  std::string server_id_;
  std::unique_ptr<mqtt::async_client> client_;

  // 最近一次状态上报，重连成功后立即补发，让 retained 状态快速恢复
  std::mutex status_mutex_;
  ServerStatusReport last_status_;
};

}  // namespace greenseer
