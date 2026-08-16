#pragma once

#include <mqtt/async_client.h>

#include "threading/pending_manager.hpp"

namespace greenseer {

// pending_manager.hpp 要求 TWaitFor 提供 set_id/id —— 映射到 Header.request_id
struct MqttPendingResponse {
  ServerMqttResponse msg;

  void set_id(uint64_t value) { msg.mutable_header()->set_request_id(value); }
  uint64_t id() const { return msg.header().request_id(); }
};

// 后端 MQTT 命令通路：发布请求到
//   /greenseer/v1/<site_id>/server/<target>/request
// target 有两种语义：server_id（主机级命令，发往指定服务器）与 vip（工位/
// 容器命令，按主题路由、不做 DB 定位，由 keepalived 实际持有该 VIP 的 agent
// 订阅执行）。订阅所有 agent 的响应 /greenseer/v1/+/server/+/response，
// 按 request_id 关联；无人订阅时 60s 超时返回 nullopt（HTTP 侧 502）。
// Start() 后台重试连接（broker 未就绪不影响 HTTP 服务），断线自动重连并重订阅。
class MqttClient {
 public:
  MqttClient(std::string broker_host, int broker_port);

  void Start();
  void Stop();

  // 发送命令并等待响应；超时/未连接/无响应返回 nullopt
  std::optional<ServerMqttResponse> Request(const std::string &site_id,
                                            const std::string &target,
                                            ServerMqttRequest &request,
                                            std::chrono::milliseconds timeout);

 private:
  void OnMessage(mqtt::const_message_ptr message);

  std::string broker_host_;
  int broker_port_;
  std::unique_ptr<mqtt::async_client> client_;
  PendingManager<MqttPendingResponse> pending_;
  std::atomic<bool> running_{false};
  std::thread connect_thread_;
};

}  // namespace greenseer
