#pragma once

#include "agent_config.hpp"
#include "db/workstation_dao.hpp"
#include "mqtt/mqtt_publisher.hpp"
#include "threading/timer_thread.hpp"

namespace greenseer {

// 命令执行：paho 回调线程只入队，单工作线程串行执行（主机级操作不并发），
// 执行完成后发布 ServerMqttResponse（回显请求 header）。
class CommandHandler {
 public:
  CommandHandler(const AgentConfig &config, MqttPublisher *publisher,
                 TimerThread *status_timer, mongocxx::pool &db_pool);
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
  void HandleCreateContainer(const ServerMqttRequest &request,
                             ServerMqttResponse &response);
  void HandleStartContainer(const ServerMqttRequest &request,
                            ServerMqttResponse &response);
  void HandleStopContainer(const ServerMqttRequest &request,
                           ServerMqttResponse &response);
  void HandleRestartContainer(const ServerMqttRequest &request,
                              ServerMqttResponse &response);
  void HandleRemoveContainer(const ServerMqttRequest &request,
                             ServerMqttResponse &response);
  void HandleCreateWorkstation(const ServerMqttRequest &request,
                               ServerMqttResponse &response);
  void HandleDeleteWorkstation(const ServerMqttRequest &request,
                               ServerMqttResponse &response);

  AgentConfig config_;
  MqttPublisher *publisher_;
  TimerThread *status_timer_;
  WorkstationDao workstation_dao_;

  std::mutex queue_mutex_;
  std::condition_variable cv_;
  std::queue<ServerMqttRequest> queue_;
  std::thread worker_;
  bool exit_ = false;
};

}  // namespace greenseer
