#pragma once

#include "mqtt/mqtt_publisher.hpp"
#include "threading/timer_thread.hpp"
#include "vip/vip_state.hpp"

namespace greenseer {

struct CommandOptions {
  std::string docker_host;
  std::string vip_state_dir;
  std::string keepalived_container_name;
  std::string keepalived_config_path;
  std::string necessi_container_prefix;
  std::string host_sleeping_marker_path;
};

// 命令执行：paho 回调线程只入队，单工作线程串行执行（主机级操作不并发），
// 执行完成后发布 ServerMqttResponse（回显请求 header）。
class CommandHandler {
 public:
  CommandHandler(CommandOptions options, MqttPublisher *publisher,
                 CachedVipState *vip_cache, TimerThread *status_timer);
  ~CommandHandler();

  void Enqueue(ServerMqttRequest request);

 private:
  void WorkerLoop();
  void Handle(const ServerMqttRequest &request);
  void Reply(const ServerMqttRequest &request, ServerMqttResponse &response);

  void HandleListNecessiVersion(const ServerMqttRequest &request,
                                ServerMqttResponse &response);
  void HandlePullNecessiVersion(const ServerMqttRequest &request,
                                ServerMqttResponse &response);
  void HandleUpdateVipConfig(const ServerMqttRequest &request,
                             ServerMqttResponse &response);
  void HandleServerSleep(const ServerMqttRequest &request,
                         ServerMqttResponse &response);
  void HandleServerWake(const ServerMqttRequest &request,
                        ServerMqttResponse &response);

  CommandOptions options_;
  MqttPublisher *publisher_;
  CachedVipState *vip_cache_;
  TimerThread *status_timer_;

  std::mutex queue_mutex_;
  std::condition_variable cv_;
  std::queue<ServerMqttRequest> queue_;
  std::thread worker_;
  bool exit_ = false;
};

}  // namespace greenseer
