#include <grpcpp/ext/proto_server_reflection_plugin.h>
#include <grpcpp/grpcpp.h>

#include <array>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>

#include "absl/flags/flag.h"
#include "absl/flags/parse.h"
#include "absl/log/globals.h"
#include "absl/log/initialize.h"
#include "absl/log/log.h"
#include "absl/strings/str_format.h"
#include "agent_service.hpp"
#include "data_cleaner.hpp"

using grpc::Server;
using grpc::ServerBuilder;

ABSL_FLAG(uint16_t, port, 50051, "Server port for the service");

using greenseer::AgentServiceImpl;
using greenseer::DataCleaner;

namespace {

constexpr double kDefaultCleanupThreshold = 0.8;
constexpr int kDefaultDiskCheckIntervalSeconds = 60;
constexpr std::string_view kDefaultDataPath = "/data/necessi/data";

double GetEnvDouble(const char *key, double default_value) {
  const char *val = std::getenv(key);
  if (val == nullptr || *val == '\0') {
    return default_value;
  }
  try {
    auto parsed = std::stod(val);
    if (parsed <= 0.0 || parsed > 1.0) {
      LOG(WARNING) << "Invalid threshold range for " << key << ": " << val
                   << ", using default " << default_value;
      return default_value;
    }
    return parsed;
  } catch (...) {
    LOG(WARNING) << "Invalid value for " << key << ": " << val
                 << ", using default " << default_value;
    return default_value;
  }
}

std::string GetEnvStr(const char *key, std::string_view default_value) {
  const char *val = std::getenv(key);
  if (val != nullptr && *val != '\0') {
    return std::string(val);
  }
  return std::string(default_value);
}

int GetEnvInt(const char *key, int default_value) {
  const char *val = std::getenv(key);
  if (val == nullptr || *val == '\0') {
    return default_value;
  }
  try {
    const int parsed = std::stoi(val);
    if (parsed <= 0) {
      LOG(WARNING) << "Invalid integer range for " << key << ": " << val
                   << ", using default " << default_value;
      return default_value;
    }
    return parsed;
  } catch (...) {
    LOG(WARNING) << "Invalid value for " << key << ": " << val
                 << ", using default " << default_value;
    return default_value;
  }
}

}  // namespace

std::unique_ptr<Server> server;

void RunServer(uint16_t port) {
  std::string const server_address = absl::StrFormat("0.0.0.0:%d", port);

  auto data_path = GetEnvStr("NECESSI_DATA_PATH", kDefaultDataPath);
  auto cleanup_threshold =
      GetEnvDouble("DISK_CLEANUP_THRESHOLD", kDefaultCleanupThreshold);
  const auto check_interval_seconds = GetEnvInt(
      "DISK_CHECK_INTERVAL_SECONDS", kDefaultDiskCheckIntervalSeconds);

  auto canonical_path = std::filesystem::weakly_canonical(data_path);
  static constexpr std::array kForbiddenPaths = {
      "/",     "/bin", "/boot", "/dev", "/etc", "/home", "/lib", "/proc",
      "/root", "/run", "/sbin", "/sys", "/tmp", "/usr",  "/var", "/data",
  };
  for (const auto *forbidden : kForbiddenPaths) {
    if (canonical_path == std::filesystem::path(forbidden)) {
      LOG(ERROR) << "NECESSI_DATA_PATH is set to a dangerous path: "
                 << data_path << " (resolved: " << canonical_path
                 << "). Refusing to start data cleanup.";
      return;
    }
  }
  if (!std::filesystem::is_directory(canonical_path)) {
    LOG(WARNING) << "NECESSI_DATA_PATH does not exist or is not a directory: "
                 << canonical_path << ". Data cleanup will be skipped until "
                 << "the directory is created.";
  }

  auto data_cleaner = std::make_shared<DataCleaner>(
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

  server->Wait();
}

int main(int argc, char **argv) {
  absl::ParseCommandLine(argc, argv);
  absl::InitializeLog();
  absl::SetMinLogLevel(absl::LogSeverityAtLeast::kInfo);
  absl::SetStderrThreshold(absl::LogSeverityAtLeast::kInfo);

  RunServer(absl::GetFlag(FLAGS_port));
  return 0;
}