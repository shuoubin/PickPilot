#pragma once
#include "alarm/alarm_reporter.hpp"
#include "alarm/alarm_rules.hpp"
#include "api/batch_api.hpp"
#include "api/container_api.hpp"
#include "api/device_api.hpp"
#include "api/device_auth_api.hpp"
#include "api/report_ws_api.hpp"
#include "api/server_api.hpp"
#include "api/site_api.hpp"
#include "api/user_api.hpp"
#include "api/workstation_api.hpp"
#include "batch/batch_job_executor.hpp"
#include "db/agent_update_dao.hpp"
#include "db/batch_job_dao.hpp"
#include "db/device_dao.hpp"
#include "db/server_dao.hpp"
#include "db/site_dao.hpp"
#include "db/update_version_dao.hpp"
#include "db/user_dao.hpp"
#include "db/workstation_dao.hpp"
#include "http/proto_json.hpp"
#include "mqtt/mqtt_client.hpp"
#include "threading/task_pool.hpp"

namespace greenseer {

class Server {
 public:
  Server(const std::string &mongodb_uri, int port,
         const std::string &mqtt_broker_host, int mqtt_broker_port);
  virtual ~Server();
  void Start();
  void Stop();

 private:
  void BootstrapAdminIfNeeded();

  std::atomic<bool> running_{false};
  std::unique_ptr<crow::SimpleApp> app_ = std::make_unique<crow::SimpleApp>();
  mongocxx::pool db_pool_;
  SiteDao site_dao_;
  UserDao user_dao_;
  ServerDao server_dao_;
  WorkstationDao workstation_dao_;
  DeviceDao device_dao_;
  UpdateVersionDao update_version_dao_;
  AgentUpdateDao agent_update_dao_;
  BatchJobDao batch_job_dao_;
  MqttClient mqtt_client_;
  // 执行器声明在 mqtt_client_ 之后：析构先于 MQTT 客户端（worker 可能在
  // Stop 后仍有在途 item 线程，析构 join 时 MQTT 已停、pending 已唤醒）
  BatchJobExecutor batch_job_executor_;
  ProtoJsonResponder responder_;
  // 长操作线程池（MQTT 命令等待/镜像仓库查询）：线程数 = 在途长操作上限
  // （kMaxLongOpsInFlight），声明在 API 成员之前保证先构造后析构；
  // Stop() 时在 app 停止前 join（mqtt 已停、pending 已唤醒，在途任务
  // 快速退出，等待中的 HTTP 线程随即返回）
  TaskPool long_op_pool_{64, 16};
  UserApi user_api_;
  SiteApi site_api_;
  ServerApi server_api_;
  WorkstationApi workstation_api_;
  ContainerApi container_api_;
  BatchApi batch_api_;
  ReportWsApi report_ws_api_;
  DeviceApi device_api_;
  DeviceAuthApi device_auth_api_;
  AlarmReporter alarm_reporter_;
  AlarmRuleEngine alarm_rule_engine_;
};

}  // namespace greenseer
