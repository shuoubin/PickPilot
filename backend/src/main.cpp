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
#include "tunnel_server.hpp"

ABSL_FLAG(uint16_t, port, 8080, "HTTP server port");
ABSL_FLAG(std::string, mongodb_uri, "mongodb://10.0.0.12:27017/",
          "MongoDB connection URI");
ABSL_FLAG(std::string, necessi_host_path, "/data/necessi",
          "Host base path for necessi workstation container volume mounts");
ABSL_FLAG(
    std::string, necessi_container_path, "/workspaces/necessi",
    "Container base path for necessi workstation container volume mounts");
ABSL_FLAG(std::string, necessi_jihu_username, "", "Jihulab user name");
ABSL_FLAG(std::string, necessi_jihu_password, "", "Jihulab user password");
ABSL_FLAG(
    int32_t, necessi_memory_mb, 10240,
    "Memory limit in MB for necessi workstation containers (0 = unlimited)");
ABSL_FLAG(uint16_t, tunnel_port, 50051, "Tunnel gRPC server port");
ABSL_FLAG(std::string, tunnel_tls_cert, "", "Tunnel server TLS certificate");
ABSL_FLAG(std::string, tunnel_tls_key, "", "Tunnel server TLS private key");
ABSL_FLAG(std::string, tunnel_tls_client_ca, "",
          "CA for verifying agent client certificates (mTLS)");
ABSL_FLAG(bool, tunnel_insecure, false,
          "Disable TLS for tunnel (development only)");
ABSL_FLAG(int, agent_offline_seconds, 45,
          "Mark agent offline after this many seconds without messages");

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

  auto tunnel_options = std::make_unique<greenseer::TunnelServerOptions>();
  tunnel_options->port = absl::GetFlag(FLAGS_tunnel_port);
  tunnel_options->tls_cert = absl::GetFlag(FLAGS_tunnel_tls_cert);
  tunnel_options->tls_key = absl::GetFlag(FLAGS_tunnel_tls_key);
  tunnel_options->tls_client_ca = absl::GetFlag(FLAGS_tunnel_tls_client_ca);
  tunnel_options->use_tls = !absl::GetFlag(FLAGS_tunnel_insecure);

  if (tunnel_options->use_tls &&
      (tunnel_options->tls_cert.empty() || tunnel_options->tls_key.empty() ||
       tunnel_options->tls_client_ca.empty())) {
    LOG(ERROR) << "Tunnel mTLS requires --tunnel_tls_cert, --tunnel_tls_key, "
                  "and --tunnel_tls_client_ca (or --tunnel_insecure for dev)";
    return 1;
  }

  // 创建Server实例
  server = std::make_unique<greenseer::Server>(
      absl::GetFlag(FLAGS_mongodb_uri), absl::GetFlag(FLAGS_port),
      std::move(tunnel_options), absl::GetFlag(FLAGS_agent_offline_seconds));

  server->Start();

  return 0;
}
