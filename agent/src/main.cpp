#include <absl/base/log_severity.h>
#include <absl/flags/flag.h>
#include <absl/flags/parse.h>
#include <absl/log/globals.h>
#include <absl/log/initialize.h>
#include <absl/log/log.h>
#include <signal.h>  // NOLINT(modernize-deprecated-headers)
#include <stdlib.h>  // NOLINT(modernize-deprecated-headers)
#include <time.h>    // NOLINT(modernize-deprecated-headers)

#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <exception>
#include <filesystem>
#include <optional>
#include <string>
#include <system_error>
#include <thread>
#include <utility>

#include "agent_config.hpp"
#include "bsoncxx/builder/basic/document.hpp"
#include "bsoncxx/builder/basic/kvp.hpp"
#include "command/command_handler.hpp"
#include "docker/container_util.hpp"
#include "mongocxx/instance-fwd.hpp"
#include "mongocxx/pool-fwd.hpp"
#include "mongocxx/uri-fwd.hpp"
#include "mqtt/mqtt_publisher.hpp"
#include "server_mqtt.pb.h"
#include "server_status_mqtt.pb.h"
#include "system/system_usage.hpp"
#include "threading/timer_thread.hpp"
#include "vip/vip_state.hpp"

ABSL_FLAG(std::string, mqtt_broker_host, "127.0.0.1", "MQTT broker host");
ABSL_FLAG(uint16_t, mqtt_broker_port, 1883, "MQTT broker port");
ABSL_FLAG(int, status_report_interval_seconds, 15,
          "Status report interval (s)");
ABSL_FLAG(int, resource_report_interval_seconds, 3,
          "Resource report interval (s)");
ABSL_FLAG(int, containers_status_report_interval_seconds, 5,
          "Containers status report interval (s)");
ABSL_FLAG(std::string, agent_ip, "",
          "Agent node IP (must match a server_info record)");
ABSL_FLAG(std::string, mongodb_uri, "mongodb://127.0.0.1:27017/",
          "MongoDB connection URI");
ABSL_FLAG(std::string, vip_state_dir, "/run/agent-vip", "VIP state directory");
ABSL_FLAG(std::string, host_sleeping_marker_path,
          "/data/greenseer/host-sleeping",
          "Marker file indicating host is in sleep mode");
ABSL_FLAG(std::string, docker_host, "unix:///var/run/docker.sock",
          "Docker daemon socket (unix:// or http://)");
ABSL_FLAG(std::string, keepalived_container_name, "greenseer-keepalived",
          "Keepalived container name on host");
ABSL_FLAG(std::string, keepalived_config_path,
          "/etc/keepalived/keepalived.conf",
          "Keepalived config file path inside agent container");
ABSL_FLAG(std::string, necessi_container_prefix, "necessi_",
          "Prefix for necessi workload containers");

namespace {

constexpr std::chrono::seconds kIdentityRetryInterval = std::chrono::seconds(5);

void ValidateFlags() {
  if (absl::GetFlag(FLAGS_agent_ip).empty()) {
    LOG(ERROR) << "--agent_ip is required";
    std::exit(1);
  }
  if (absl::GetFlag(FLAGS_status_report_interval_seconds) <= 0) {
    LOG(ERROR) << "--status_report_interval_seconds must be > 0";
    std::exit(1);
  }
  if (absl::GetFlag(FLAGS_resource_report_interval_seconds) <= 0) {
    LOG(ERROR) << "--resource_report_interval_seconds must be > 0";
    std::exit(1);
  }
}

bool IsHostSleeping(const std::string &marker_path) {
  std::error_code error;
  return std::filesystem::exists(marker_path, error);
}

// 从 server_info 按 IP 解析 server_id 与 site_id；未找到则重试
struct ServerIdentity {
  std::string server_id;
  std::string site_id;
};

std::optional<ServerIdentity> ResolveServerIdentity(
    mongocxx::pool &pool, const std::string &agent_ip) {
  try {
    auto client = pool.acquire();
    auto collection = (*client)["necessi"]["server_info"];
    const auto doc = collection.find_one(bsoncxx::builder::basic::make_document(
        bsoncxx::builder::basic::kvp("ip", agent_ip)));
    if (!doc) {
      return std::nullopt;
    }

    ServerIdentity identity;
    identity.server_id = doc->view()["_id"].get_oid().value.to_string();
    auto iter = doc->view().find("site_id");
    if (iter != doc->view().end()) {
      identity.site_id = iter->get_string().value;
    }
    return identity;
  } catch (const std::exception &e) {
    LOG(WARNING) << "ResolveServerIdentity failed: " << e.what();
    return std::nullopt;
  }
}

void BlockShutdownSignals() {
  // sigset_t 在 glibc 中定义于内部头 bits/types/sigset_t.h（<signal.h> 已包含）
  // NOLINTNEXTLINE(misc-include-cleaner)
  sigset_t blocked;
  sigemptyset(&blocked);
  sigaddset(&blocked, SIGINT);
  sigaddset(&blocked, SIGTERM);
  if (pthread_sigmask(SIG_BLOCK, &blocked, nullptr) != 0) {
    LOG(FATAL) << "pthread_sigmask failed";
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
  ValidateFlags();
  BlockShutdownSignals();

  const mongocxx::instance mongo_instance;
  mongocxx::pool pool(mongocxx::uri(absl::GetFlag(FLAGS_mongodb_uri)));

  const std::string agent_ip = absl::GetFlag(FLAGS_agent_ip);
  const std::string vip_state_dir = absl::GetFlag(FLAGS_vip_state_dir);
  const std::string sleeping_marker =
      absl::GetFlag(FLAGS_host_sleeping_marker_path);

  // 身份解析：server_info 记录可能晚于 agent 启动（先建场地/服务器再上电）
  ServerIdentity identity;
  while (identity.server_id.empty()) {
    if (auto resolved = ResolveServerIdentity(pool, agent_ip)) {
      identity = std::move(*resolved);
      LOG(INFO) << "Resolved server identity: server_id=" << identity.server_id
                << ", site_id=" << identity.site_id;
      break;
    }
    LOG(WARNING) << "server_info record not found for ip=" << agent_ip
                 << ", retrying in " << kIdentityRetryInterval.count() << "s";
    std::this_thread::sleep_for(kIdentityRetryInterval);
  }

  greenseer::AgentConfig config;
  config.mqtt_broker_host = absl::GetFlag(FLAGS_mqtt_broker_host);
  config.mqtt_broker_port = absl::GetFlag(FLAGS_mqtt_broker_port);
  config.agent_ip = agent_ip;
  config.site_id = identity.site_id;
  config.server_id = identity.server_id;
  config.mongodb_uri = absl::GetFlag(FLAGS_mongodb_uri);
  config.docker_host = absl::GetFlag(FLAGS_docker_host);
  config.vip_state_dir = vip_state_dir;
  config.keepalived_container_name =
      absl::GetFlag(FLAGS_keepalived_container_name);
  config.keepalived_config_path = absl::GetFlag(FLAGS_keepalived_config_path);
  config.necessi_container_prefix =
      absl::GetFlag(FLAGS_necessi_container_prefix);
  config.host_sleeping_marker_path = sleeping_marker;
  config.status_report_interval_seconds =
      absl::GetFlag(FLAGS_status_report_interval_seconds);
  config.resource_report_interval_seconds =
      absl::GetFlag(FLAGS_resource_report_interval_seconds);

  greenseer::MqttPublisher publisher(config);
  while (!publisher.Start()) {
    LOG(WARNING) << "MQTT connect failed, retrying in "
                 << kIdentityRetryInterval.count() << "s";
    std::this_thread::sleep_for(kIdentityRetryInterval);
  }

  // 预热 CPU 采样，保证第一次 resource 上报就有有效值
  greenseer::SystemUsageCollector::CollectCpuUsage();

  greenseer::TimerThread status_timer(
      [&] {
        // 每周期读一次活跃 VIP：先对账命令订阅集（server_id 主题 + 活跃 VIP
        // 主题），再复用同一结果填状态上报
        const auto active_vips =
            greenseer::ReadActiveVipsFromStateDir(vip_state_dir);
        publisher.SyncSubscriptions(active_vips);
        greenseer::ServerStatusReport report;
        report.set_ip(agent_ip);
        report.set_agent_version(GREENSSER_VERSION);
        report.set_status(IsHostSleeping(sleeping_marker)
                              ? greenseer::SERVER_STATE_SLEEPING
                              : greenseer::SERVER_STATE_ONLINE);
        for (const auto &vip : active_vips) {
          report.add_vips(vip);
        }
        publisher.PublishStatusReport(report);
      },
      std::chrono::seconds(
          absl::GetFlag(FLAGS_status_report_interval_seconds)));

  greenseer::TimerThread containers_status_timer(
      [&] {
        // 枚举失败时跳过发布：retain 会覆盖上次真实状态，空列表会造成
        // 「没有容器」的假象
        if (const auto necessi_containers = greenseer::ListNecessiContainers(
                config.necessi_container_prefix)) {
          publisher.PublishContainerStatusReport(*necessi_containers);
        }
      },
      std::chrono::seconds(
          absl::GetFlag(FLAGS_containers_status_report_interval_seconds)));

  greenseer::TimerThread resource_timer(
      [&] {
        const auto disk = greenseer::SystemUsageCollector::CollectDiskUsage();
        const auto memory =
            greenseer::SystemUsageCollector::CollectMemoryUsage();
        const double cpu = greenseer::SystemUsageCollector::CollectCpuUsage();
        publisher.PublishDiskReport(disk.total_bytes, disk.used_bytes);
        publisher.PublishMemoryReport(memory.total_bytes, memory.used_bytes);
        publisher.PublishCpuReport(cpu);
      },
      std::chrono::seconds(
          absl::GetFlag(FLAGS_resource_report_interval_seconds)));

  // 立即各上报一次，不等第一个周期
  status_timer.Wake();
  resource_timer.Wake();
  containers_status_timer.Wake();

  // 命令处理（声明在 timers 之后，析构时先停命令线程再停 timers）
  greenseer::CommandHandler command_handler(config, &publisher, &status_timer,
                                            pool);
  publisher.SetCommandHandler(
      [&command_handler](greenseer::ServerMqttRequest request,
                         std::string response_topic) {
        command_handler.Enqueue(std::move(request), std::move(response_topic));
      });

  sigset_t wait_mask;
  sigemptyset(&wait_mask);
  sigaddset(&wait_mask, SIGINT);
  sigaddset(&wait_mask, SIGTERM);

  int received = 0;
  if (sigwait(&wait_mask, &received) != 0) {
    return 1;
  }

  LOG(INFO) << "Received signal: " << received << ", shutting down";
  publisher.Stop();
  return 0;
}
