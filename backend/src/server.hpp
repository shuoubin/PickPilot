#pragma once
#include "alarm/alarm_reporter.hpp"
#include "alarm/alarm_rules.hpp"
#include "api/batch_api.hpp"
#include "api/container_api.hpp"
#include "api/report_ws_api.hpp"
#include "api/server_api.hpp"
#include "api/site_api.hpp"
#include "api/user_api.hpp"
#include "api/workstation_api.hpp"
#include "batch/batch_job_executor.hpp"
#include "db/agent_update_dao.hpp"
#include "db/batch_job_dao.hpp"
#include "db/server_dao.hpp"
#include "db/site_dao.hpp"
#include "db/update_version_dao.hpp"
#include "db/user_dao.hpp"
#include "db/workstation_dao.hpp"
#include "http/proto_json.hpp"
#include "mqtt/mqtt_client.hpp"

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
  UpdateVersionDao update_version_dao_;
  AgentUpdateDao agent_update_dao_;
  BatchJobDao batch_job_dao_;
  MqttClient mqtt_client_;
  // 执行器声明在 mqtt_client_ 之后：析构先于 MQTT 客户端（worker 可能在
  // Stop 后仍有在途 item 线程，析构 join 时 MQTT 已停、pending 已唤醒）
  BatchJobExecutor batch_job_executor_;
  ProtoJsonResponder responder_;
  UserApi user_api_;
  SiteApi site_api_;
  ServerApi server_api_;
  WorkstationApi workstation_api_;
  ContainerApi container_api_;
  BatchApi batch_api_;
  ReportWsApi report_ws_api_;
  AlarmReporter alarm_reporter_;
  AlarmRuleEngine alarm_rule_engine_;
};

}  // namespace greenseer
