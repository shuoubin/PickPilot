#include "server.hpp"

#include <absl/flags/declare.h>
#include <absl/flags/flag.h>
#include <absl/log/log.h>

#include <cstdint>
#include <string>

#include "auth/auth_helper.hpp"
#include "mongocxx/uri-fwd.hpp"
#include "server_status_mqtt.pb.h"
#include "user_http.pb.h"

ABSL_DECLARE_FLAG(std::string, bootstrap_admin_username);
ABSL_DECLARE_FLAG(std::string, bootstrap_admin_password);
ABSL_DECLARE_FLAG(std::string, feishu_webhook_url);
ABSL_DECLARE_FLAG(std::string, feishu_secret);

namespace greenseer {

// HTTP 工作线程数：其中至多 kMaxLongOpsInFlight 个（见 proto_json.hpp）
// 可能被池化长操作占用（等待 MQTT 响应），其余始终可用于快速接口与
// WebSocket——大量"目标服务器离线"的慢请求无法占满全部工作线程
constexpr int kConcurrency = 80;

Server::Server(const std::string &mongodb_uri, int port,
               const std::string &mqtt_broker_host, int mqtt_broker_port)
    : db_pool_(mongocxx::uri(mongodb_uri)),
      site_dao_(db_pool_),
      user_dao_(db_pool_, site_dao_),
      server_dao_(db_pool_),
      workstation_dao_(db_pool_),
      device_dao_(db_pool_),
      update_version_dao_(db_pool_),
      agent_update_dao_(db_pool_),
      batch_job_dao_(db_pool_),
      mqtt_client_(mqtt_broker_host, mqtt_broker_port),
      batch_job_executor_(batch_job_dao_, workstation_dao_, server_dao_,
                          update_version_dao_, agent_update_dao_, mqtt_client_),
      user_api_(*app_, responder_, user_dao_),
      site_api_(*app_, responder_, site_dao_),
      server_api_(*app_, responder_, server_dao_, site_dao_, mqtt_client_,
                  agent_update_dao_, long_op_pool_),
      workstation_api_(*app_, responder_, workstation_dao_, server_dao_,
                       site_dao_, mqtt_client_, update_version_dao_,
                       long_op_pool_),
      container_api_(*app_, responder_, workstation_dao_, mqtt_client_,
                     long_op_pool_),
      batch_api_(*app_, responder_, batch_job_dao_, workstation_dao_,
                 server_dao_, batch_job_executor_),
      report_ws_api_(*app_, responder_, workstation_dao_),
      device_api_(*app_, responder_, device_dao_, site_dao_),
      device_auth_api_(*app_, responder_, device_dao_),
      alarm_reporter_(absl::GetFlag(FLAGS_feishu_webhook_url),
                      absl::GetFlag(FLAGS_feishu_secret)),
      alarm_rule_engine_(alarm_reporter_, server_dao_, workstation_dao_,
                         site_dao_) {
  app_->port(port);
  // 服务器删除后即时清理告警状态（RefreshHostedWorkstations 每 tick 兜底）
  server_api_.SetServerRemovedCallback([this](const std::string &server_id) {
    alarm_rule_engine_.RemoveServer(server_id);
  });
}

void Server::Start() {
  if (running_.exchange(true)) {
    return;
  }

  BootstrapAdminIfNeeded();
  // 报告转发钩子必须先于 Start()：起连后 retained 报告立即涌入，
  // 快照缓存即时预热；漏设则要等下一次上报才可见（最多 3s）。
  mqtt_client_.SetReportHandler(
      [this](const std::string &topic, const ServerReport &report) {
        report_ws_api_.Broadcast(topic, report);
        alarm_rule_engine_.OnServerReport(topic, report);
      });
  mqtt_client_.Start();
  batch_job_executor_.Start();
  user_api_.Register();
  site_api_.Register();
  server_api_.Register();
  workstation_api_.Register();
  container_api_.Register();
  batch_api_.Register();
  report_ws_api_.Register();
  device_api_.Register();
  device_auth_api_.Register();

  app_->concurrency(kConcurrency).run();
}

void Server::Stop() {
  if (!running_.exchange(false)) {
    return;
  }
  // 顺序敏感：先停执行器认领，再停 MQTT（pending_.Cancel() 唤醒在途
  // item 线程的等待，使其落库失败后自然退出），随后 join 长操作池
  // （在途 MQTT 等待已被唤醒，等待中的 HTTP 线程随即拿到结果返回），
  // 最后停 HTTP
  batch_job_executor_.Stop();
  mqtt_client_.Stop();
  long_op_pool_.Stop();
  app_->stop();
}

Server::~Server() { Stop(); }

void Server::BootstrapAdminIfNeeded() {
  int64_t user_count = 0;
  if (!user_dao_.Count(user_count)) {
    LOG(ERROR) << "Failed to count users";
    return;
  }
  if (user_count > 0) {
    return;
  }

  const std::string username = absl::GetFlag(FLAGS_bootstrap_admin_username);
  const std::string password = absl::GetFlag(FLAGS_bootstrap_admin_password);
  if (username.empty() || password.empty()) {
    LOG(WARNING) << "User table is empty, set --bootstrap_admin_username and "
                    "--bootstrap_admin_password to create initial admin";
    return;
  }

  CreateUserHttpRequest request;
  request.set_username(username);
  request.set_password(password);
  request.set_role(USER_ROLE_ADMIN);

  CreateUserHttpResponse response;
  const std::string password_hash = AuthHelper::HashPassword(password);
  if (password_hash.empty() ||
      !user_dao_.Create(request, password_hash, response)) {
    LOG(ERROR) << "Failed to create initial admin: " << response.message();
    return;
  }
  LOG(INFO) << "Created initial admin user: " << username;
}

}  // namespace greenseer
