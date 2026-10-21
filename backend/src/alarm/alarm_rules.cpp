#include "alarm_rules.hpp"

#include <absl/log/log.h>

#include <chrono>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include "alarm/alarm_cards.hpp"
#include "alarm/alarm_reporter.hpp"
#include "container_status_mqtt.pb.h"
#include "db/server_dao.hpp"
#include "db/site_dao.hpp"
#include "db/workstation_dao.hpp"
#include "mqtt/topic_util.hpp"
#include "server_http.pb.h"
#include "server_status_mqtt.pb.h"
#include "server_util.pb.h"

namespace greenseer {

AlarmRuleEngine::AlarmRuleEngine(AlarmReporter &reporter, ServerDao &server_dao,
                                 WorkstationDao &workstation_dao,
                                 SiteDao &site_dao)
    : reporter_(reporter),
      server_dao_(server_dao),
      workstation_dao_(workstation_dao),
      site_dao_(site_dao),
      worker_([this] { WorkerLoop(); }),
      tick_thread_([this] { TickLoop(); }) {}

AlarmRuleEngine::~AlarmRuleEngine() {
  // 先停 tick 线程（不再有新入队），worker 排空剩余队列后退出，
  // 停机时在途卡片仍发出
  {
    std::lock_guard const lock(tick_mutex_);
    tick_stopped_ = true;
  }
  tick_cv_.notify_all();
  if (tick_thread_.joinable()) {
    tick_thread_.join();
  }
  {
    std::lock_guard const lock(queue_mutex_);
    stopped_ = true;
  }
  queue_cv_.notify_all();
  if (worker_.joinable()) {
    worker_.join();
  }
}

void AlarmRuleEngine::OnServerReport(const std::string &topic,
                                     const ServerReport &report) {
  const auto site = net::mqtt::ServerReportTopicSite(topic);
  const auto server_id = net::mqtt::ServerReportTopicServerId(topic);
  if (!site.has_value() || !server_id.has_value()) {
    return;  // 非报告主题（防御：正常只收到报告主题）
  }

  std::lock_guard const lock(mutex_);
  // 该服务器的首帧：打一次 agent 实际使用的 site_id（排查场地归属与
  // 生产过滤时，这是唯一能看到真实上报 topic 的地方）
  if (server_site_.find(*server_id) == server_site_.end()) {
    LOG(INFO) << "AlarmRuleEngine: first report from server " << *server_id
              << " on site " << (site->empty() ? "<empty>" : *site);
  }
  server_site_[*server_id] = *site;
  switch (report.payload_case()) {
    case ServerReport::kServerInfo:
      HandleServerStatus(*server_id, report.server_info());
      break;
    case ServerReport::kMemoryReport:
      HandleServerMemory(*server_id, report.memory_report());
      break;
    case ServerReport::kDiskReport:
      HandleServerDisk(*server_id, report.disk_report());
      break;
    case ServerReport::kContainersReport:
      HandleContainers(*server_id, report.containers_report());
      break;
    default:
      break;  // CPU 帧等不参与规则评估
  }
}

void AlarmRuleEngine::HandleServerStatus(const std::string &server_id,
                                         const ServerStatusReport &info) {
  const auto now_steady = std::chrono::steady_clock::now();
  StatusState &state = server_status_[server_id];
  // 异常态 = OFFLINE；SLEEPING 为正常运维状态（server_sleep 命令主动
  // 休眠，容器已停），不计异常。恢复 = 回到 ONLINE/SLEEPING
  const bool was_anomaly = state.status == SERVER_STATE_OFFLINE;
  const bool is_anomaly = info.status() == SERVER_STATE_OFFLINE;
  if (was_anomaly && !is_anomaly) {
    // 恢复：只对持续 >= 5 分钟的异常缓冲恢复提示（按帧检测，
    // tick 之间的短事件不漏）
    if (now_steady - state.anomaly_start >= kMinAnomalyDuration) {
      server_recoveries_.push_back({server_id, "", state.status, info.status(),
                                    now_steady - state.anomaly_start,
                                    std::chrono::system_clock::now()});
    }
  } else if (!was_anomaly && is_anomaly) {
    // 首报即异常（status==-1）也记录，anomaly_from 保持 -1
    // （卡片文案显示 UNKNOWN）
    state.EnterAnomaly(info.status(), now_steady,
                       std::chrono::system_clock::now());
  }
  // 异常态内部迁移不告警、不重置起点
  state.status = info.status();
  // 活跃 VIP（keepalived 状态目录）：托管过滤用，随状态帧刷新
  server_active_vips_[server_id].assign(info.vips().begin(), info.vips().end());
}

void AlarmRuleEngine::RecordMetric(
    bool exceeded, MetricState &state,
    std::chrono::system_clock::time_point now_wall, long double percent,
    std::map<std::string, MetricWindowRecord> &window, const std::string &key) {
  if (exceeded) {
    if (state.consecutive < kConsecutiveThreshold) {
      ++state.consecutive;
    }
    // 满 5 次即达标：持续超限期间每帧刷新该小时窗口记录（最新百分比
    // + 时间，整点出卡时"同一实体只记最近一次记录"）
    if (state.consecutive == kConsecutiveThreshold) {
      MetricWindowRecord &record = window[key];
      record.percent = percent;
      record.alarm_time = now_wall;
    }
  } else {
    // 回落清零：再次超限需重新累计 5 次；窗口记录保留（历史真实）
    state.consecutive = 0;
  }
}

void AlarmRuleEngine::HandleServerMemory(const std::string &server_id,
                                         const ServerMemoryReport &report) {
  // total==0 视为缺数据：按未达标处理，中断"连续"计数
  // long double 可精确表示 uint64，避免精度损失（内存/磁盘总量超 2^53）
  const bool exceeded =
      report.total_bytes() > 0 &&
      static_cast<long double>(report.used_bytes()) * 100.0L /
              static_cast<long double>(report.total_bytes()) >=
          kMemoryThresholdPercent;
  const long double percent =
      report.total_bytes() > 0
          ? static_cast<long double>(report.used_bytes()) * 100.0L /
                static_cast<long double>(report.total_bytes())
          : 0.0L;
  RecordMetric(exceeded, server_memory_[server_id],
               std::chrono::system_clock::now(), percent, server_memory_window_,
               server_id);
}

void AlarmRuleEngine::HandleServerDisk(const std::string &server_id,
                                       const ServerDiskReport &report) {
  const bool exceeded =
      report.total_bytes() > 0 &&
      static_cast<long double>(report.used_bytes()) * 100.0L /
              static_cast<long double>(report.total_bytes()) >=
          kDiskThresholdPercent;
  const long double percent =
      report.total_bytes() > 0
          ? static_cast<long double>(report.used_bytes()) * 100.0L /
                static_cast<long double>(report.total_bytes())
          : 0.0L;
  RecordMetric(exceeded, server_disk_[server_id],
               std::chrono::system_clock::now(), percent, server_disk_window_,
               server_id);
}

void AlarmRuleEngine::HandleContainers(const std::string &server_id,
                                       const ContainerStatusReport &report) {
  std::unordered_set<std::string> seen;
  seen.reserve(report.containers_size());
  const auto now_steady = std::chrono::steady_clock::now();
  const auto now_wall = std::chrono::system_clock::now();
  for (const auto &container : report.containers()) {
    const std::string key = server_id + "/" + container.name();
    seen.insert(key);

    // 托管过滤：备用 VIP 工位未挂本机，其停止容器不算异常——跳过全部
    // 跟踪并擦除旧状态（VIP 迁走后不再告警/发恢复提示；托管集合缺失或
    // 容器名解析失败时保守按原行为跟踪）
    if (IsContainerUnhosted(server_id, container.name(),
                            hosted_workstations_)) {
      container_memory_.erase(key);
      container_status_.erase(key);
      continue;
    }

    // 内存阈值：limit==0 视为缺数据（非运行态/采集失败），中断连续计数
    const bool exceeded =
        container.memory_limit_bytes() > 0 &&
        static_cast<long double>(container.memory_used_bytes()) * 100.0L /
                static_cast<long double>(container.memory_limit_bytes()) >=
            kMemoryThresholdPercent;
    const long double percent =
        container.memory_limit_bytes() > 0
            ? static_cast<long double>(container.memory_used_bytes()) * 100.0L /
                  static_cast<long double>(container.memory_limit_bytes())
            : 0.0L;
    RecordMetric(exceeded, container_memory_[key], now_wall, percent,
                 container_memory_window_, key);

    // 状态迁移：异常 -> 正常恢复提示（附时长）；异常态内部迁移不告警、
    // 不重置起点。正常 = RUNNING/HEALTHY（仅配置了 healthcheck 的容器
    // 上报 HEALTHY/UNHEALTHY 细分，无 healthcheck 的仍为 RUNNING）
    StatusState &state = container_status_[key];
    const bool is_normal = !IsContainerAnomaly(container.status());
    const bool was_anomaly =
        state.status != -1 && IsContainerAnomaly(state.status);
    if (was_anomaly && is_normal) {
      if (now_steady - state.anomaly_start >= kMinAnomalyDuration) {
        container_recoveries_.push_back(
            {key, container.name(), state.status, container.status(),
             now_steady - state.anomaly_start, now_wall});
      }
    } else if (!was_anomaly && !is_normal) {
      // 首次上报即异常不告警，但记录起点供下线卡与恢复时长
      state.EnterAnomaly(container.status(), now_steady, now_wall);
    }
    state.status = container.status();
  }

  // 本帧未出现的容器（已从 docker 移除）：丢弃状态且不告警——服务器
  // 离线由服务器状态规则覆盖，避免 agent 重启/列表窗口抖动告警风暴。
  // 窗口记录保留：属当前小时真实历史，整点 tick 自然清空
  for (auto it = container_memory_.begin(); it != container_memory_.end();) {
    if (IsContainerKeyOfServer(it->first, server_id) &&
        seen.count(it->first) == 0) {
      it = container_memory_.erase(it);
    } else {
      ++it;
    }
  }
  for (auto it = container_status_.begin(); it != container_status_.end();) {
    if (IsContainerKeyOfServer(it->first, server_id) &&
        seen.count(it->first) == 0) {
      it = container_status_.erase(it);
    } else {
      ++it;
    }
  }
}

void AlarmRuleEngine::RemoveServer(const std::string &server_id) {
  std::lock_guard const lock(mutex_);
  server_status_.erase(server_id);
  server_memory_.erase(server_id);
  server_disk_.erase(server_id);
  server_memory_window_.erase(server_id);
  server_disk_window_.erase(server_id);
  server_site_.erase(server_id);
  server_active_vips_.erase(server_id);
  hosted_workstations_.erase(server_id);
  for (auto it = container_status_.begin(); it != container_status_.end();) {
    if (IsContainerKeyOfServer(it->first, server_id)) {
      it = container_status_.erase(it);
    } else {
      ++it;
    }
  }
  for (auto it = container_memory_.begin(); it != container_memory_.end();) {
    if (IsContainerKeyOfServer(it->first, server_id)) {
      it = container_memory_.erase(it);
    } else {
      ++it;
    }
  }
  for (auto it = container_memory_window_.begin();
       it != container_memory_window_.end();) {
    if (IsContainerKeyOfServer(it->first, server_id)) {
      it = container_memory_window_.erase(it);
    } else {
      ++it;
    }
  }
  // 缓冲中的恢复事件一并丢弃，避免下一个 tick 冲洗出已删除服务器的提示
  for (auto it = server_recoveries_.begin(); it != server_recoveries_.end();) {
    if (it->entity == server_id) {
      it = server_recoveries_.erase(it);
    } else {
      ++it;
    }
  }
  for (auto it = container_recoveries_.begin();
       it != container_recoveries_.end();) {
    if (ServerIdOfKey(it->entity) == server_id) {
      it = container_recoveries_.erase(it);
    } else {
      ++it;
    }
  }
}

void AlarmRuleEngine::RefreshHostedWorkstations() {
  // 锁内快照全部出现过的 server（site_id + active_vips；无状态帧的
  // 服务器 vips 为空）
  std::map<std::string, std::pair<std::string, std::vector<std::string>>>
      snapshot;
  {
    std::lock_guard const lock(mutex_);
    for (const auto &[server_id, site_id] : server_site_) {
      const auto vips_it = server_active_vips_.find(server_id);
      snapshot[server_id] = {site_id, vips_it != server_active_vips_.end()
                                          ? vips_it->second
                                          : std::vector<std::string>{}};
    }
  }

  // 锁外 DB 查询；fresh 从旧缓存复制起。
  std::map<std::string, std::unordered_set<std::string>> fresh;
  {
    std::lock_guard const lock(mutex_);
    fresh = hosted_workstations_;
  }
  for (const auto &[server_id, site_and_vips] : snapshot) {
    const std::string &site_id = site_and_vips.first;
    const std::vector<std::string> &vips = site_and_vips.second;

    // 已删除服务器：清理全部状态并静默（删除接口已即时清理，此处每 tick
    // 兜底，覆盖绕过接口的删除/其他实例删除等路径；GetById 查询出错也会
    // 走此分支，状态从下一帧重新积累，避免瞬态 DB 故障被误当删除）
    ServerInfo server_info;
    if (!server_dao_.GetById(server_id, server_info)) {
      LOG(INFO) << "AlarmRuleEngine: server missing, clearing alarm state: "
                << server_id;
      RemoveServer(server_id);
      fresh.erase(server_id);
      continue;
    }
    // 主题里的 site_id 与 server_info.site_id 不一致：场地/服务器重建后
    // agent 仍带旧 site_id 上报，生产过滤会按错误的场地判定（且 site_name
    // 是创建时的快照，界面上看不出来）
    if (site_id != server_info.site_id()) {
      LOG(WARNING) << "AlarmRuleEngine: site_id mismatch for server "
                   << server_id
                   << ": topic=" << (site_id.empty() ? "<empty>" : site_id)
                   << ", server_info=" << server_info.site_id()
                   << " (alarm filter uses the topic site_id)";
    }
    if (site_id.empty()) {
      // 主题站点段为空（agent 未配 --site_id）：不参与生产过滤，告警恒上报
      LOG(WARNING) << "AlarmRuleEngine: empty site_id in report topic for "
                   << "server " << server_id << ", production filter skipped";
      fresh.erase(server_id);
      continue;
    }
    if (server_info.vip_configs_size() == 0) {
      fresh.erase(server_id);  // 无 VIP 配置：不做托管过滤
      continue;
    }
    if (vips.empty()) {
      fresh[server_id] = {};  // 备用机：无活跃 VIP，托管集合为空
      continue;
    }
    std::vector<std::string> names;
    if (!workstation_dao_.ListWorkstationNamesByVips(vips, site_id, names)) {
      LOG(ERROR) << "AlarmRuleEngine: refresh hosted workstations failed for "
                 << server_id;
      continue;
    }
    fresh[server_id] =
        std::unordered_set<std::string>(names.begin(), names.end());
  }

  // 生产环境标记：按当前出现过的 site_id 各查一次；查不到/字段缺失按
  // 生产环境处理（保守不过滤，避免瞬态 DB 故障误吞真实告警）
  std::map<std::string, bool> fresh_production;
  {
    std::set<std::string> site_ids;
    for (const auto &[server_id, site_and_vips] : snapshot) {
      if (!site_and_vips.first.empty()) {
        site_ids.insert(site_and_vips.first);
      }
    }
    for (const auto &site_id : site_ids) {
      bool is_production = true;
      if (!site_dao_.GetProduction(site_id, is_production)) {
        // 查不到/异常一律按生产处理（具体原因由 GetProduction 打日志）
        is_production = true;
      }
      // 每 tick 打印当前判定：现网排查"测试场地还在上报告警"时，
      // 一眼即可确认过滤器对该场地取到的是什么值
      LOG(INFO) << "AlarmRuleEngine: production filter: site " << site_id
                << " is_production=" << (is_production ? "true" : "false");
      fresh_production[site_id] = is_production;
    }
  }
  std::lock_guard const lock(mutex_);
  hosted_workstations_ = std::move(fresh);
  site_production_ = std::move(fresh_production);
}

}  // namespace greenseer
