#pragma once

#include <mqtt/async_client.h>

#include <atomic>
#include <functional>
#include <memory>
#include <string>

#include "server_status_mqtt.pb.h"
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
// target 有两种语义：server_id（主机级命令与创建工位，发往指定服务器）与
// workstation_id（工位/容器命令，按主题路由、不做服务器定位，由当前托管该
// 工位（keepalived 实际持有其 VIP）的 agent 订阅执行）。订阅所有 agent 的
// 响应 /greenseer/v1/+/server/+/response，按 request_id 关联；无人订阅时
// 60s 超时返回 nullopt（HTTP 侧 502）。
// 另订阅状态上报 /greenseer/v1/+/server/+/report/+，只解析不消费。
// Start() 后台重试连接（broker 未就绪不影响 HTTP 服务），断线自动重连并重订阅。
class MqttClient {
 public:
  MqttClient(std::string broker_host, int broker_port);

  void Start();
  void Stop();

  // 发送命令并等待响应；超时/未连接/无响应/被取消返回 nullopt。
  // cancel_flag 可选（批量任务终止用）：置位后 ≤200ms 内中断等待并
  // 取消 pending 登记；调用方按 flag 区分「超时」与「已取消」文案
  std::optional<ServerMqttResponse> Request(
      const std::string &site_id, const std::string &target,
      ServerMqttRequest &request, std::chrono::milliseconds timeout,
      const std::shared_ptr<std::atomic<bool>> &cancel_flag = nullptr);

  // 报告转发钩子（WS 推送用）。必须在 Start() 之前设置：
  // 起连后 retained 报告会立即涌来（快照缓存靠它们预热），
  // 晚于 Start() 设置会漏掉这批消息。回调运行在 paho 回调线程，
  // 同步调用期间 report 引用有效。
  void SetReportHandler(
      std::function<void(const std::string &topic, const ServerReport &report)>
          handler) {
    report_handler_ = std::move(handler);
  }

 private:
  void OnMessage(mqtt::const_message_ptr message);

  std::string broker_host_;
  int broker_port_;
  std::unique_ptr<mqtt::async_client> client_;
  PendingManager<MqttPendingResponse> pending_;
  std::function<void(const std::string &, const ServerReport &)>
      report_handler_;
  std::atomic<bool> running_{false};
  std::thread connect_thread_;
};

}  // namespace greenseer
