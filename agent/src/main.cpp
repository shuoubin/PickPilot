#include <pthread.h>

#include <array>
#include <atomic>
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
#include "data_cleaner.hpp"
#include "flags.hpp"
#include "mongocxx/instance.hpp"
#include "tunnel_client.hpp"

ABSL_FLAG(std::string, backend_host, "127.0.0.1", "Backend tunnel server host");
ABSL_FLAG(uint16_t, backend_port, 50053, "Backend tunnel server port");
ABSL_FLAG(std::string, tls_ca, "", "CA certificate for backend TLS");
ABSL_FLAG(std::string, tls_client_cert, "", "Client certificate for mTLS");
ABSL_FLAG(std::string, tls_client_key, "", "Client private key for mTLS");
ABSL_FLAG(std::string, tls_server_name, "",
          "Override TLS hostname check (dev only; e.g. robot-manager when "
          "connecting by IP)");
ABSL_FLAG(bool, tls_insecure, false,
          "Disable TLS for tunnel (development only)");
ABSL_FLAG(int, heartbeat_idle_seconds, 15,
          "Send heartbeat after this many idle seconds");
ABSL_FLAG(int, resource_report_interval_seconds, 3,
          "Interval in seconds between server resource usage reports");
ABSL_FLAG(int, container_report_interval_seconds, 20,
          "Interval in seconds between container state reports");
ABSL_FLAG(int, reconnect_initial_ms, 3000,
          "Initial reconnect backoff in milliseconds");
ABSL_FLAG(int, reconnect_max_ms, 1200'000,
          "Maximum reconnect backoff in milliseconds");
ABSL_FLAG(std::string, necessi_data_path, "/data/necessi/data",
          "Data directory monitored for disk cleanup");
ABSL_FLAG(double, disk_cleanup_threshold, 0.8,
          "Disk usage threshold in (0, 1] to trigger cleanup");
ABSL_FLAG(int, disk_check_interval_seconds, 60,
          "Interval in seconds between disk usage checks");
ABSL_FLAG(std::string, necessi_models_path, "/data/necessi/models",
          "Root directory for published model files");
ABSL_FLAG(std::string, vip_state_dir, "/run/agent-vip",
          "VIP state directory path");
ABSL_FLAG(std::string, keepalived_container_name, "greenseer-keepalived",
          "Keepalived container name on host");
ABSL_FLAG(std::string, keepalived_config_path,
          "/etc/keepalived/keepalived.conf",
          "Keepalived config file path inside agent container");
ABSL_FLAG(std::string, necessi_container_prefix, "necessi_",
          "Prefix for necessi workload containers");
ABSL_FLAG(std::string, host_sleeping_marker_path,
          "/data/greenseer/host-sleeping",
          "Marker file indicating host is in sleep mode");
ABSL_FLAG(std::string, agent_ip, "", "Agent node IP reported to backend");
ABSL_FLAG(std::string, mongodb_uri, "mongodb://127.0.0.1:27017/",
          "MongoDB connection URI for necessi database");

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
  const auto resource_interval =
      absl::GetFlag(FLAGS_resource_report_interval_seconds);
  if (resource_interval <= 0) {
    LOG(WARNING) << "Invalid resource_report_interval_seconds: "
                 << resource_interval << ", using default 3";
    absl::SetFlag(&FLAGS_resource_report_interval_seconds, 3);
  }
  const auto container_interval =
      absl::GetFlag(FLAGS_container_report_interval_seconds);
  if (container_interval <= 0) {
    LOG(WARNING) << "Invalid container_report_interval_seconds: "
                 << container_interval << ", using default 20";
    absl::SetFlag(&FLAGS_container_report_interval_seconds, 20);
  }
}

void BlockShutdownSignals() {
  sigset_t blocked;
  sigemptyset(&blocked);
  sigaddset(&blocked, SIGINT);
  sigaddset(&blocked, SIGTERM);
  if (pthread_sigmask(SIG_BLOCK, &blocked, nullptr) != 0) {
    PLOG(FATAL) << "pthread_sigmask failed";
  }
}

}  // namespace

int main(int argc, char **argv) {
  setenv("TZ", "Asia/Shanghai", 1);
  tzset();

  absl::ParseCommandLine(argc, argv);
  absl::InitializeLog();
  absl::SetMinLogLevel(absl::LogSeverityAtLeast::kInfo);
  absl::SetStderrThreshold(absl::LogSeverityAtLeast::kInfo);
  ValidateAndNormalizeFlags();
  BlockShutdownSignals();

  const mongocxx::instance mongo_instance;

  auto options = std::make_unique<greenseer::TunnelClientOptions>();
  options->backend_host = absl::GetFlag(FLAGS_backend_host);
  options->backend_port = absl::GetFlag(FLAGS_backend_port);
  options->tls_ca = absl::GetFlag(FLAGS_tls_ca);
  options->tls_client_cert = absl::GetFlag(FLAGS_tls_client_cert);
  options->tls_client_key = absl::GetFlag(FLAGS_tls_client_key);
  options->tls_server_name = absl::GetFlag(FLAGS_tls_server_name);
  options->use_tls = !absl::GetFlag(FLAGS_tls_insecure);
  options->heartbeat_idle_seconds = absl::GetFlag(FLAGS_heartbeat_idle_seconds);
  options->resource_report_interval_seconds =
      absl::GetFlag(FLAGS_resource_report_interval_seconds);
  options->container_report_interval_seconds =
      absl::GetFlag(FLAGS_container_report_interval_seconds);
  options->reconnect_initial_ms = absl::GetFlag(FLAGS_reconnect_initial_ms);
  options->reconnect_max_ms = absl::GetFlag(FLAGS_reconnect_max_ms);
  options->vip_state_dir = absl::GetFlag(FLAGS_vip_state_dir);
  options->keepalived_container_name =
      absl::GetFlag(FLAGS_keepalived_container_name);
  options->keepalived_config_path = absl::GetFlag(FLAGS_keepalived_config_path);
  options->necessi_container_prefix =
      absl::GetFlag(FLAGS_necessi_container_prefix);
  options->host_sleeping_marker_path =
      absl::GetFlag(FLAGS_host_sleeping_marker_path);
  options->agent_ip = absl::GetFlag(FLAGS_agent_ip);
  options->necessi_data_path = absl::GetFlag(FLAGS_necessi_data_path);
  options->disk_threshold = absl::GetFlag(FLAGS_disk_cleanup_threshold);
  options->disk_check_interval =
      absl::GetFlag(FLAGS_disk_check_interval_seconds);
  options->mongodb_uri = absl::GetFlag(FLAGS_mongodb_uri);

  if (options->mongodb_uri.empty()) {
    LOG(ERROR) << "MongoDB URI is required (--mongodb_uri)";
    return 1;
  }

  if (options->use_tls &&
      (options->tls_ca.empty() || options->tls_client_cert.empty() ||
       options->tls_client_key.empty())) {
    LOG(ERROR) << "Tunnel mTLS requires --tls_ca, --tls_client_cert, and "
                  "--tls_client_key (or --tls_insecure for dev)";
    return 1;
  }

  greenseer::TunnelClient client{std::move(options)};

  std::thread shutdown_watcher([&] {
    sigset_t wait_mask;
    sigemptyset(&wait_mask);
    sigaddset(&wait_mask, SIGINT);
    sigaddset(&wait_mask, SIGTERM);

    int received = 0;
    if (sigwait(&wait_mask, &received) != 0) {
      return;
    }

    LOG(INFO) << "Received signal: " << received;
    client.Disconnect();
  });

  client.RunUntilDisconnected();
  LOG(INFO) << "Server stopped, shutting down";
  if (shutdown_watcher.joinable()) {
    shutdown_watcher.join();
  }
  return 0;
}
