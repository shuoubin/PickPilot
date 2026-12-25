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
#include <filesystem>
#include <optional>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include "agent_config.hpp"
#include "command/command_handler.hpp"
#include "data_cleaner.hpp"
#include "db/workstation_dao.hpp"
#include "docker/container_util.hpp"
#include "mongocxx/instance-fwd.hpp"
#include "mongocxx/pool-fwd.hpp"
#include "mongocxx/uri-fwd.hpp"
#include "mqtt/mqtt_publisher.hpp"
#include "server_mqtt.pb.h"
#include "server_status_mqtt.pb.h"
#include "server_util.pb.h"
#include "system/system_usage.hpp"
#include "threading/timer_thread.hpp"
#include "update/agent_update.hpp"
#include "vip/vip_state.hpp"
#include "vip/vip_takeover.hpp"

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
ABSL_FLAG(std::string, server_id, "", "server info id");
ABSL_FLAG(std::string, site_id, "", "site id");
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
ABSL_FLAG(std::string, necessi_host_path, "/data/necessi",
          "Host path prefix mounted into necessi containers");
ABSL_FLAG(std::string, necessi_gpus, "all",
          "GPU request for necessi containers (all/N, empty disables)");
ABSL_FLAG(std::string, agent_container_prefix, "agent-node",
          "Prefix for agent self container names");
ABSL_FLAG(std::string, necessi_data_path, "/data/necessi/data",
          "Data directory monitored for disk cleanup");
ABSL_FLAG(double, disk_cleanup_threshold, 0.8,
          "Disk usage threshold in (0, 1] to trigger cleanup");
ABSL_FLAG(int, disk_check_interval_seconds, 60,
          "Interval in seconds between disk usage checks");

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
  const auto threshold = absl::GetFlag(FLAGS_disk_cleanup_threshold);
  if (threshold <= 0.0 || threshold > 1.0) {
    LOG(WARNING) << "Invalid disk_cleanup_threshold: " << threshold
                 << ", using default 0.8";
    absl::SetFlag(&FLAGS_disk_cleanup_threshold, 0.8);
  }
  if (absl::GetFlag(FLAGS_disk_check_interval_seconds) <= 0) {
    LOG(WARNING) << "Invalid disk_check_interval_seconds: "
                 << absl::GetFlag(FLAGS_disk_check_interval_seconds)
                 << ", using default 60";
    absl::SetFlag(&FLAGS_disk_check_interval_seconds, 60);
  }
}

bool IsHostSleeping(const std::string &marker_path) {
  std::error_code error;
  return std::filesystem::exists(marker_path, error);
}

// 汇总本机活跃 VIP 下、本场地托管的工位 id（工位命令主题订阅用）；任一
// vip 的 DB 查询失败返回 nullopt，调用方跳过本周期订阅对账，避免误退订
// 工位主题导致命令无人接收
std::optional<std::vector<std::string>> CollectHostedWorkstationIds(
    const std::string &site_id, const std::vector<std::string> &active_vips,
    greenseer::WorkstationDao &workstation_dao) {
  std::vector<std::string> ids;
  for (const auto &vip : active_vips) {
    std::vector<std::string> vip_ids;
    if (!workstation_dao.ListWorkstationIdsByVip(vip, site_id, vip_ids)) {
      LOG(ERROR) << "Failed to resolve workstation ids for vip " << vip;
      return std::nullopt;
    }
    ids.insert(ids.end(), vip_ids.begin(), vip_ids.end());
  }
  return ids;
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
  const std::string site_id = absl::GetFlag(FLAGS_site_id);
  const std::string server_id = absl::GetFlag(FLAGS_server_id);
  const std::string vip_state_dir = absl::GetFlag(FLAGS_vip_state_dir);
  const std::string sleeping_marker =
      absl::GetFlag(FLAGS_host_sleeping_marker_path);

  greenseer::AgentConfig config;
  config.mqtt_broker_host = absl::GetFlag(FLAGS_mqtt_broker_host);
  config.mqtt_broker_port = absl::GetFlag(FLAGS_mqtt_broker_port);
  config.agent_ip = agent_ip;
  config.server_id = server_id;
  config.site_id = site_id;
  config.mongodb_uri = absl::GetFlag(FLAGS_mongodb_uri);
  config.docker_host = absl::GetFlag(FLAGS_docker_host);
  config.vip_state_dir = vip_state_dir;
  config.keepalived_container_name =
      absl::GetFlag(FLAGS_keepalived_container_name);
  config.keepalived_config_path = absl::GetFlag(FLAGS_keepalived_config_path);
  config.necessi_container_prefix =
      absl::GetFlag(FLAGS_necessi_container_prefix);
  config.necessi_host_path = absl::GetFlag(FLAGS_necessi_host_path);
  config.necessi_gpus = absl::GetFlag(FLAGS_necessi_gpus);
  config.agent_container_prefix = absl::GetFlag(FLAGS_agent_container_prefix);
  config.host_sleeping_marker_path = sleeping_marker;
  config.status_report_interval_seconds =
      absl::GetFlag(FLAGS_status_report_interval_seconds);
  config.resource_report_interval_seconds =
      absl::GetFlag(FLAGS_resource_report_interval_seconds);

  greenseer::WorkstationDao workstation_dao(pool);

  greenseer::MqttPublisher publisher(config);
  // 托管工位 provider（重连全量重订阅用）：读 VIP 状态目录 + 站点本地库；
  // 必须在 Start() 前设置（connected_handler 重连时调用）
  publisher.SetHostedWorkstationProvider(
      [&workstation_dao, vip_state_dir, site_id = config.site_id] {
        const auto active_vips =
            greenseer::ReadActiveVipsFromStateDir(vip_state_dir);
        const auto ids =
            CollectHostedWorkstationIds(site_id, active_vips, workstation_dao);
        return ids.value_or(std::vector<std::string>{});
      });
  while (!publisher.Start()) {
    LOG(WARNING) << "MQTT connect failed, retrying in "
                 << kIdentityRetryInterval.count() << "s"
                 << ", site_id: " << site_id << ", server_id: " << server_id;
    std::this_thread::sleep_for(kIdentityRetryInterval);
  }

  // agent 自更新收尾：启动时清理上次更新的容器残留（已停的保留最近一个
  // 作回滚点）；30s 后再兜底停掉仍运行的重复实例（崩溃场景双活；正常
  // 交接旧 agent 已在回复后自杀，不会误伤）
  greenseer::GroomAgentContainers(config.docker_host,
                                  config.agent_container_prefix,
                                  /*stop_running_duplicates=*/false);
  std::thread([docker_host = config.docker_host,
               prefix = config.agent_container_prefix] {
    std::this_thread::sleep_for(std::chrono::seconds(30));
    greenseer::GroomAgentContainers(docker_host, prefix,
                                    /*stop_running_duplicates=*/true);
  }).detach();

  // 预热 CPU 采样，保证第一次 resource 上报就有有效值
  greenseer::SystemUsageCollector::CollectCpuUsage();

  // VIP 接管：status_timer 每周期对账，新出现的 VIP 部署其工位 necessi 容器。
  // 在 timers 之前构造，析构晚于 timers（status lambda 按引用捕获它）
  greenseer::VipTakeover vip_takeover(config, pool);

  // 声明在 status_timer 之前：status lambda 需要捕获它，接管启动容器后
  // Wake 刷新容器状态上报
  greenseer::TimerThread containers_status_timer(
      [&] {
        // 休眠中跳过上报：容器已全部停止（EXITED），列表对展示无意义，
        // 且避免每 5s 重复保留过期列表
        if (IsHostSleeping(sleeping_marker)) {
          return;
        }
        // 枚举失败时跳过发布：retain 会覆盖上次真实状态，空列表会造成
        // 「没有容器」的假象
        if (const auto necessi_containers = greenseer::ListNecessiContainers(
                config.necessi_container_prefix)) {
          auto containers = *necessi_containers;
          greenseer::CollectContainerResourceUsage(containers);
          publisher.PublishContainerStatusReport(containers);
        }
      },
      std::chrono::seconds(
          absl::GetFlag(FLAGS_containers_status_report_interval_seconds)));

  greenseer::TimerThread status_timer(
      [&] {
        // 每周期读一次活跃 VIP：先汇总托管工位并对账命令订阅集（server_id
        // 主题 + 托管工位主题），再做 VIP 接管对账，最后复用同一结果填状态上报
        const auto active_vips =
            greenseer::ReadActiveVipsFromStateDir(vip_state_dir);
        const auto hosted_ids = CollectHostedWorkstationIds(
            config.site_id, active_vips, workstation_dao);
        if (hosted_ids) {
          publisher.SyncSubscriptions(*hosted_ids);
        } else {
          LOG(ERROR) << "Skip command subscription reconcile: failed to "
                        "collect hosted workstation ids";
        }
        const bool host_sleeping = IsHostSleeping(sleeping_marker);
        if (vip_takeover.Check(active_vips, host_sleeping)) {
          containers_status_timer.Wake();
        }
        greenseer::ServerStatusReport report;
        report.set_ip(agent_ip);
        report.set_agent_version(GREENSSER_VERSION);
        report.set_status(host_sleeping ? greenseer::SERVER_STATE_SLEEPING
                                        : greenseer::SERVER_STATE_ONLINE);
        for (const auto &vip : active_vips) {
          report.add_vips(vip);
        }
        publisher.PublishStatusReport(report);
      },
      std::chrono::seconds(
          absl::GetFlag(FLAGS_status_report_interval_seconds)));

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

  // 磁盘清理：本地部署通过阈值触发，按日期目录从旧到新删除数据
  const greenseer::DataCleaner data_cleaner(
      absl::GetFlag(FLAGS_necessi_data_path),
      absl::GetFlag(FLAGS_disk_cleanup_threshold),
      std::chrono::seconds(absl::GetFlag(FLAGS_disk_check_interval_seconds)));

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
