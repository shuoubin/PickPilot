#pragma once

#include "agent_config.hpp"
#include "db/workstation_dao.hpp"
#include "mqtt/mqtt_publisher.hpp"
#include "threading/timer_thread.hpp"

namespace greenseer {

// 命令执行：paho 回调线程只入队，单工作线程串行执行（主机级操作不并发），
// 执行完成后发布 ServerMqttResponse（回显请求 header）。队列元素携带响应
// 主题：server_id 命令回 server_id 响应主题，VIP 命令回 VIP 响应主题。
class CommandHandler {
 public:
  CommandHandler(AgentConfig config, MqttPublisher *publisher,
                 TimerThread *status_timer, mongocxx::pool &db_pool);
  ~CommandHandler();

  void Enqueue(ServerMqttRequest request, std::string response_topic);

 private:
  struct CommandTask {
    ServerMqttRequest request;
    std::string response_topic;
  };

  void WorkerLoop();
  void Handle(const CommandTask &task);
  void Reply(const ServerMqttRequest &request,
             const std::string &response_topic, ServerMqttResponse &response);

  void HandleListNecessiVersion(const ServerMqttRequest &request,
                                ServerMqttResponse &response) const;
  void HandlePullNecessiVersion(const ServerMqttRequest &request,
                                ServerMqttResponse &response) const;
  void HandleUpdateAgent(const ServerMqttRequest &request,
                         ServerMqttResponse &response) const;
  void HandleGetAgentConfig(const ServerMqttRequest &request,
                            ServerMqttResponse &response) const;
  void HandleListAgentVersions(const ServerMqttRequest &request,
                               ServerMqttResponse &response) const;
  void HandleUpdateVipConfig(const ServerMqttRequest &request,
                             ServerMqttResponse &response);
  void HandleServerSleep(const ServerMqttRequest &request,
                         ServerMqttResponse &response);
  void HandleServerWake(const ServerMqttRequest &request,
                        ServerMqttResponse &response);
  void HandleCreateContainer(const ServerMqttRequest &request,
                             ServerMqttResponse &response) const;
  void HandleStartContainer(const ServerMqttRequest &request,
                            ServerMqttResponse &response) const;
  void HandleStopContainer(const ServerMqttRequest &request,
                           ServerMqttResponse &response) const;
  void HandleRestartContainer(const ServerMqttRequest &request,
                              ServerMqttResponse &response) const;
  void HandleRemoveContainer(const ServerMqttRequest &request,
                             ServerMqttResponse &response) const;
  void HandleCreateWorkstation(const ServerMqttRequest &request,
                               ServerMqttResponse &response);
  void HandleDeleteWorkstation(const ServerMqttRequest &request,
                               ServerMqttResponse &response);
  void HandleUpdateNecessi(const ServerMqttRequest &request,
                           ServerMqttResponse &response);

  AgentConfig config_;
  MqttPublisher *publisher_;
  TimerThread *status_timer_;
  WorkstationDao workstation_dao_;

  std::mutex queue_mutex_;
  std::condition_variable cv_;
  std::queue<CommandTask> queue_;
  std::thread worker_;
  bool exit_ = false;
};

}  // namespace greenseer
