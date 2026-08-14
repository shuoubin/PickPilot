#include "server.hpp"

ABSL_FLAG(uint16_t, port, 8080, "HTTP server port");
ABSL_FLAG(std::string, mongodb_uri, "mongodb://10.0.0.12:27017/",
          "MongoDB connection URI");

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
  server = std::make_unique<greenseer::Server>(absl::GetFlag(FLAGS_mongodb_uri),
                                               absl::GetFlag(FLAGS_port));

  server->Start();

  return 0;
}
