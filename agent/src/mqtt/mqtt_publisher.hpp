#pragma once

#include <mqtt/async_client.h>

#include <docker/container_util.hpp>

#include "agent_config.hpp"

namespace greenseer {

// MQTT 连接生命周期与上报/命令收发（paho-mqtt-cpp async_client）。
// Start() 返回 false 表示首次连接失败，由调用方重试；连接建立后的断线
// 由 async_client 的 automatic_reconnect 自动重连（重连后重新订阅命令主题）。
//
// 命令订阅集 = 自己的 server_id 请求主题（主机级命令）∪ 当前活跃 VIP 的请求
// 主题（工位/容器命令，由 keepalived MASTER 持有该 VIP 的本机订阅）。订阅集由
// SyncSubscriptions 按活跃 VIP 对账（status_timer 驱动），重连时直接重读 VIP
// 状态目录全量重订阅。命令响应按来源主题回复：server_id 命令回 server_id 响应
// 主题，VIP 命令回 VIP 响应主题。
class MqttPublisher {
 public:
  explicit MqttPublisher(const AgentConfig &config);

  bool Start();
  void Stop();

  void PublishStatusReport(const ServerStatusReport &report);
  void PublishCpuReport(double usage);
  void PublishMemoryReport(uint64_t total_bytes, uint64_t used_bytes);
  void PublishDiskReport(uint64_t total_bytes, uint64_t used_bytes);
  void PublishContainerStatusReport(
      const std::vector<greenseer::NecessiContainer> &containers);

  // 对账命令订阅集：期望集 = server_id 请求主题 ∪ 每个活跃 VIP 的请求主题，
  // 与当前订阅 diff 后增量订阅/退订。单一线程（status_timer）调用。
  void SyncSubscriptions(const std::vector<std::string> &active_vips);

  // 命令通路：收到 ServerMqttRequest 时回调（paho 回调线程，应只入队），
  // response_topic 为按来源主题对应的响应主题。
  void SetCommandHandler(
      std::function<void(ServerMqttRequest, std::string response_topic)>
          handler);
  void PublishCommandResponse(const std::string &topic,
                              const ServerMqttResponse &response);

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
  std::string vip_state_dir_;
  std::unique_ptr<mqtt::async_client> client_;
  std::function<void(ServerMqttRequest, std::string response_topic)>
      command_handler_;

  // 命令订阅集（含 server_id 请求主题）；connected_handler（paho 线程）与
  // SyncSubscriptions（status_timer 线程）都会修改，必须持锁访问
  std::mutex subscription_mutex_;
  std::unordered_set<std::string> subscribed_topics_;

  // 最近一次状态上报，重连成功后立即补发，让 retained 状态快速恢复
  std::mutex status_mutex_;
  ServerStatusReport last_status_;
};

}  // namespace greenseer
