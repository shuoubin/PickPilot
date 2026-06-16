#include <csignal>
#include <iostream>

#include "absl/flags/flag.h"
#include "absl/flags/parse.h"
#include "absl/log/globals.h"
#include "absl/log/initialize.h"
#include "absl/log/log.h"
#include "flags.hpp"
#include "grpcpp/grpcpp.h"
#include "mongocxx/instance.hpp"
#include "mongocxx/pool.hpp"
#include "mongocxx/uri.hpp"
#include "server.hpp"

ABSL_FLAG(uint16_t, port, 8080, "Server port for the service");
ABSL_FLAG(std::string, mongodb_uri, "mongodb://10.0.0.12:27017/",
          "MongoDB connection URI");
ABSL_FLAG(std::string, necessi_host_path, "/data/necessi",
          "Host base path for necessi workstation container volume mounts");
ABSL_FLAG(
    std::string, necessi_container_path, "/workspaces/necessi",
    "Container base path for necessi workstation container volume mounts");
ABSL_FLAG(std::string, necessi_jihu_username, "", "Jihulab user name");
ABSL_FLAG(std::string, necessi_jihu_password, "", "Jihulab user password");

std::unique_ptr<greenseer::Server> server;

void ExitHandler(int signal) {
  LOG(INFO) << "Received signal: " << signal;
  if (server) {
    server->Stop();
  }
}

int main(int argc, char **argv) {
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
  server = std::make_unique<greenseer::Server>(absl::GetFlag(FLAGS_mongodb_uri),
                                               absl::GetFlag(FLAGS_port));

  server->Start();

  return 0;
}