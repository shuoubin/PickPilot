#include <absl/base/log_severity.h>
#include <absl/flags/flag.h>
#include <absl/flags/parse.h>
#include <absl/log/globals.h>
#include <absl/log/initialize.h>
#include <absl/log/log.h>
#include <stdlib.h>  // NOLINT(modernize-deprecated-headers)
#include <time.h>    // NOLINT(modernize-deprecated-headers)

#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <memory>
#include <string>

#include "mongocxx/instance-fwd.hpp"
#include "server.hpp"

ABSL_FLAG(uint16_t, port, 8080, "HTTP server port");
ABSL_FLAG(std::string, mongodb_uri, "mongodb://10.0.0.12:27017/",
          "MongoDB connection URI");
ABSL_FLAG(std::string, mqtt_broker_host, "127.0.0.1", "MQTT broker host");
ABSL_FLAG(uint16_t, mqtt_broker_port, 1883, "MQTT broker port");
ABSL_FLAG(std::string, necessi_jihu_username, "", "Jihulab user name");
ABSL_FLAG(std::string, necessi_jihu_password, "", "Jihulab user password");
// agent-node 镜像仓库凭据：necessi 账号无 agent-node 仓库权限，需单独账号
ABSL_FLAG(std::string, greenseer_jihu_username, "",
          "Jihulab user name for agent-node registry");
ABSL_FLAG(std::string, greenseer_jihu_password, "",
          "Jihulab user password for agent-node registry");
ABSL_FLAG(std::string, feishu_webhook_url, "",
          "Feishu custom bot webhook URL (empty disables alarm reporting)");
ABSL_FLAG(std::string, feishu_secret, "", "Feishu custom bot signing secret");
ABSL_FLAG(int, alarm_cooldown_seconds, 300,
          "Alarm cooldown in seconds: minimum interval between two threshold "
          "alarms of the same target (server memory/disk, container memory); "
          "while continuously exceeding, one alarm per cooldown period. "
          "0 disables the cooldown (alarm on every qualifying frame)");
ABSL_FLAG(std::string, jwt_secret, "greenseer-dev-secret-change-me",
          "JWT signing secret");
ABSL_FLAG(int, jwt_expiry_hours, 24, "JWT token expiry in hours");
ABSL_FLAG(std::string, bootstrap_admin_username, "",
          "Initial admin user name, used when the user table is empty");
ABSL_FLAG(std::string, bootstrap_admin_password, "",
          "Initial admin password, used when the user table is empty");

std::unique_ptr<greenseer::Server> server;

void ExitHandler(int signal) {
  LOG(INFO) << "Received signal: " << signal;
  if (server) {
    server->Stop();
  }
}

int main(int argc, char **argv) {
  setenv("TZ", "Asia/Shanghai", 1);
  tzset();

  // 优雅退出
  signal(SIGINT, ExitHandler);
  signal(SIGTERM, ExitHandler);

  // 解析命令行参数
  absl::ParseCommandLine(argc, argv);

  // 初始化日志
  absl::InitializeLog();
  absl::SetMinLogLevel(absl::LogSeverityAtLeast::kInfo);
  absl::SetStderrThreshold(absl::LogSeverityAtLeast::kInfo);

  // 初始化MongoDB实例
  const mongocxx::instance instance;

  // 创建Server实例
  server = std::make_unique<greenseer::Server>(
      absl::GetFlag(FLAGS_mongodb_uri), absl::GetFlag(FLAGS_port),
      absl::GetFlag(FLAGS_mqtt_broker_host),
      absl::GetFlag(FLAGS_mqtt_broker_port));

  server->Start();

  return 0;
}
