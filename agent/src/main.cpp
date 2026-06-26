#include <grpcpp/ext/proto_server_reflection_plugin.h>
#include <grpcpp/grpcpp.h>
#include <pthread.h>

#include <array>
#include <chrono>
#include <csignal>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>

#include "absl/flags/flag.h"
#include "absl/flags/parse.h"
#include "absl/log/globals.h"
#include "absl/log/initialize.h"
#include "absl/log/log.h"
#include "absl/strings/str_format.h"
#include "agent_service.hpp"
#include "data_cleaner.hpp"
#include "flags.hpp"

using grpc::Server;
using grpc::ServerBuilder;

ABSL_FLAG(uint16_t, port, 50051, "Server port for the service");
ABSL_FLAG(std::string, necessi_data_path, "/data/necessi/data",
          "Data directory monitored for disk cleanup");
ABSL_FLAG(double, disk_cleanup_threshold, 0.8,
          "Disk usage threshold in (0, 1] to trigger cleanup");
ABSL_FLAG(int, disk_check_interval_seconds, 60,
          "Interval in seconds between disk usage checks");
ABSL_FLAG(std::string, necessi_models_path, "/data/necessi/models",
          "Root directory for published model files");

namespace {

void ValidateAndNormalizeFlags() {
  auto threshold = absl::GetFlag(FLAGS_disk_cleanup_threshold);
  if (threshold <= 0.0 || threshold > 1.0) {
    LOG(WARNING) << "Invalid disk_cleanup_threshold: " << threshold
                 << ", using default 0.8";
    absl::SetFlag(&FLAGS_disk_cleanup_threshold, 0.8);
  }
  const auto interval = absl::GetFlag(FLAGS_disk_check_interval_seconds);
  if (interval <= 0) {
    LOG(WARNING) << "Invalid disk_check_interval_seconds: " << interval
                 << ", using default 60";
    absl::SetFlag(&FLAGS_disk_check_interval_seconds, 60);
  }
}

}  // namespace

using greenseer::AgentServiceImpl;
using greenseer::DataCleaner;

std::unique_ptr<Server> server;
std::shared_ptr<DataCleaner> data_cleaner;

void BlockShutdownSignals() {
  sigset_t blocked;
  sigemptyset(&blocked);
  sigaddset(&blocked, SIGINT);
  sigaddset(&blocked, SIGTERM);
  if (pthread_sigmask(SIG_BLOCK, &blocked, nullptr) != 0) {
    PLOG(FATAL) << "pthread_sigmask failed";
  }
}

void WatchShutdownSignals() {
  sigset_t wait_mask;
  sigemptyset(&wait_mask);
  sigaddset(&wait_mask, SIGINT);
  sigaddset(&wait_mask, SIGTERM);

  int received = 0;
  if (sigwait(&wait_mask, &received) != 0) {
    return;
  }

  LOG(INFO) << "Received signal: " << received;
  if (data_cleaner) {
    data_cleaner->StopMonitoring();
  }
  if (server) {
    server->Shutdown();
  }
}

void RunServer(uint16_t port) {
  std::string const server_address = absl::StrFormat("0.0.0.0:%d", port);

  const auto data_path = absl::GetFlag(FLAGS_necessi_data_path);
  const auto cleanup_threshold = absl::GetFlag(FLAGS_disk_cleanup_threshold);
  const auto check_interval_seconds =
      absl::GetFlag(FLAGS_disk_check_interval_seconds);

  auto canonical_path = std::filesystem::weakly_canonical(data_path);
  static constexpr std::array kForbiddenPaths = {
      "/",     "/bin", "/boot", "/dev", "/etc", "/home", "/lib", "/proc",
      "/root", "/run", "/sbin", "/sys", "/tmp", "/usr",  "/var", "/data",
  };
  for (const auto *forbidden : kForbiddenPaths) {
    if (canonical_path == std::filesystem::path(forbidden)) {
      LOG(ERROR) << "necessi_data_path is set to a dangerous path: "
                 << data_path << " (resolved: " << canonical_path
                 << "). Refusing to start data cleanup.";
      return;
    }
  }
  if (!std::filesystem::is_directory(canonical_path)) {
    LOG(WARNING) << "necessi_data_path does not exist or is not a directory: "
                 << canonical_path << ". Data cleanup will be skipped until "
                 << "the directory is created.";
  }

  data_cleaner = std::make_shared<DataCleaner>(
      canonical_path, cleanup_threshold,
      std::chrono::seconds(check_interval_seconds));
  data_cleaner->StartMonitoring();

  AgentServiceImpl service(data_cleaner);

  grpc::reflection::InitProtoReflectionServerBuilderPlugin();
  ServerBuilder builder;

  builder.AddListeningPort(server_address, grpc::InsecureServerCredentials());

  builder.RegisterService(&service);

  // grpc keepalive 配置
  builder.AddChannelArgument(GRPC_ARG_KEEPALIVE_TIME_MS,
                             10 * 60 * 1000);  // 10 min
  builder.AddChannelArgument(GRPC_ARG_KEEPALIVE_TIMEOUT_MS,
                             20 * 1000);  // 20 sec
  builder.AddChannelArgument(GRPC_ARG_KEEPALIVE_PERMIT_WITHOUT_CALLS, 1);
  builder.AddChannelArgument(
      GRPC_ARG_HTTP2_MIN_RECV_PING_INTERVAL_WITHOUT_DATA_MS,
      10 * 1000);  // 10 sec

  server = builder.BuildAndStart();

  LOG(INFO) << "Server listening on " << server_address;

  std::thread shutdown_watcher(WatchShutdownSignals);
  server->Wait();

  LOG(INFO) << "Server stopped, shutting down";
  if (shutdown_watcher.joinable()) {
    shutdown_watcher.join();
  }
  server.reset();
  data_cleaner.reset();
}

int main(int argc, char **argv) {
  absl::ParseCommandLine(argc, argv);
  absl::InitializeLog();
  absl::SetMinLogLevel(absl::LogSeverityAtLeast::kInfo);
  absl::SetStderrThreshold(absl::LogSeverityAtLeast::kInfo);
  ValidateAndNormalizeFlags();
  BlockShutdownSignals();

  RunServer(absl::GetFlag(FLAGS_port));
  return 0;
}
