#include "alarm_rules.hpp"

#include <absl/log/log.h>
#include <absl/strings/str_format.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

#include "alarm/alarm_reporter.hpp"
#include "container_status_mqtt.pb.h"
#include "crow/json.h"
#include "db/server_dao.hpp"
#include "db/site_dao.hpp"
#include "db/workstation_dao.hpp"
#include "mqtt/topic_util.hpp"
#include "necessi_container_name.hpp"
#include "server_http.pb.h"
#include "server_status_mqtt.pb.h"
#include "server_util.pb.h"

namespace greenseer {

namespace {

// 告警规则阈值（百分比）
constexpr double kMemoryThresholdPercent = 90.0;
constexpr double kDiskThresholdPercent = 85.0;
// 连续超限上报次数（内存/磁盘帧 3s、容器帧 5s 周期）
constexpr int kConsecutiveThreshold = 5;
// 下线/恢复判定：异常需持续达到的最短时长
constexpr auto kMinAnomalyDuration = std::chrono::minutes(5);
// tick 聚合窗口
constexpr auto kFiveMinuteTick = std::chrono::minutes(5);
constexpr auto kOneHour = std::chrono::hours(1);
// docker ContainerState（见 container_status_mqtt.proto 注释），2 = RUNNING
constexpr int32_t kContainerStateRunning = 2;
// running 的 healthcheck 细分（agent 仅对配置了 healthcheck 的容器上报），
// 8 = HEALTHY 视为正常，9 = UNHEALTHY 落入异常（非 RUNNING 分支）
constexpr int32_t kContainerStateHealthy = 8;
// 容器名前缀（与 agent 默认 --necessi_container_prefix 一致；后端无
// 该 flag，解析容器名时固定使用，同 report_ws_api.cpp 约定）
constexpr std::string_view kNecessiContainerPrefix = "necessi_";
// 飞书卡片模板 id/版本：6 张卡片模板（下线/指标告警/恢复提示 ×
// 服务器/容器）。模板变量见 alarm_rule 新规：
//   告警卡 = begin_time + end_time + alarm_infos[]（alarm_time +
//   alarm_info + server_name/container_name）
//   恢复卡 = begin_time + end_time + note_infos[]（note_time +
//   note_info + server_name/container_name）
constexpr std::string_view kContainerOfflineCardTemplateId = "AAqTftrvcXVZw";
constexpr std::string_view kServerOfflineCardTemplateId = "AAqTftyBviHlD";
constexpr std::string_view kContainerMetricCardTemplateId = "AAqTfeiviMHy2";
constexpr std::string_view kServerMetricCardTemplateId = "AAqTfdE6BBzs2";
constexpr std::string_view kContainerRecoveryNoteTemplateId = "AAqTftFKVmUKL";
constexpr std::string_view kServerRecoveryNoteTemplateId = "AAqTfNO2NiML9";
constexpr std::string_view kCardTemplateVersion = "1.0.2";

// 卡片时间字段统一用 "YYYY-MM-DD HH:MM:SS" 格式（TZ=Asia/Shanghai，
// backend main.cpp 已设置）
std::string FormatWallTime(std::chrono::system_clock::time_point time_point) {
  const auto local_time = std::chrono::system_clock::to_time_t(time_point);
  std::tm tm_buf{};
  localtime_r(&local_time, &tm_buf);
  return absl::StrFormat("%04d-%02d-%02d %02d:%02d:%02d", tm_buf.tm_year + 1900,
                         tm_buf.tm_mon + 1, tm_buf.tm_mday, tm_buf.tm_hour,
                         tm_buf.tm_min, tm_buf.tm_sec);
}

// 卡片窗口起止时间只用 "HH:mm"（begin_time/end_time 字段用）
std::string FormatWallTimeHM(std::chrono::system_clock::time_point time_point) {
  const auto local_time = std::chrono::system_clock::to_time_t(time_point);
  std::tm tm_buf{};
  localtime_r(&local_time, &tm_buf);
  return absl::StrFormat("%02d:%02d", tm_buf.tm_hour, tm_buf.tm_min);
}

// 异常持续时长文案：<60s 显示秒，否则 分+秒（恢复提示用）
std::string FormatElapsed(std::chrono::steady_clock::duration elapsed) {
  const auto total_seconds =
      std::chrono::duration_cast<std::chrono::seconds>(elapsed).count();
  if (total_seconds < 60) {
    return absl::StrFormat("%lld 秒", total_seconds);
  }
  return absl::StrFormat("%lld 分 %02lld 秒", total_seconds / 60,
                         total_seconds % 60);
}

// 组装批量卡片模板消息：时间字段（begin_time/end_time）与条目数组由
// 调用方放入 variables，这里统一填充模板 id/版本
FeishuCardTemplate MakeBatchCard(std::string_view template_id,
                                 crow::json::wvalue variables) {
  FeishuCardTemplate card;
  card.template_id = std::string(template_id);
  card.template_version_name = std::string(kCardTemplateVersion);
  card.template_variables_json = variables.dump();
  return card;
}

const char *ServerStateName(int state) {
  switch (state) {
    case SERVER_STATE_ONLINE:
      return "ONLINE";
    case SERVER_STATE_OFFLINE:
      return "OFFLINE";
    case SERVER_STATE_SLEEPING:
      return "SLEEPING";
    default:
      return "UNSPECIFIED";
  }
}

const char *ContainerStateName(int32_t status) {
  switch (status) {
    case 0:
      return "CREATED";
    case 1:
      return "RESTARTING";
    case 2:
      return "RUNNING";
    case 3:
      return "REMOVING";
    case 4:
      return "PAUSED";
    case 5:
      return "EXITED";
    case 6:
      return "DEAD";
    case 8:
      return "HEALTHY";
    case 9:
      return "UNHEALTHY";
    default:
      return "UNSPECIFIED";
  }
}

using StateNameFn = const char *(*)(int);

// 单行文案构建（与现网卡片文案风格一致）
std::string MemoryLine(const std::string &ctx, long double percent) {
  return absl::StrFormat(
      "%s: 内存使用率 %.1Lf%%（阈值 %.0Lf%%），连续 %d 次上报超限", ctx,
      percent, kMemoryThresholdPercent, kConsecutiveThreshold);
}

std::string DiskLine(const std::string &ctx, long double percent) {
  return absl::StrFormat(
      "%s: 磁盘使用率 %.1Lf%%（阈值 %.0Lf%%），连续 %d 次上报超限", ctx,
      percent, kDiskThresholdPercent, kConsecutiveThreshold);
}

// prev==-1 表示首报即异常：无前一状态，直接写当前状态（如 UNHEALTHY/
// OFFLINE），不写 "UNKNOWN -> xxx"
std::string StatusChangeLine(const std::string &ctx, StateNameFn name_fn,
                             int prev, int next) {
  if (prev == -1) {
    return absl::StrFormat("%s: %s", ctx, name_fn(next));
  }
  return absl::StrFormat("%s: 状态变化 %s -> %s", ctx, name_fn(prev),
                         name_fn(next));
}

std::string RecoveryNoteLine(const std::string &ctx, StateNameFn name_fn,
                             int prev, int next,
                             std::chrono::steady_clock::duration elapsed) {
  return absl::StrFormat("%s: 状态变化 %s -> %s, 异常持续 %s", ctx,
                         prev == -1 ? "UNKNOWN" : name_fn(prev), name_fn(next),
                         FormatElapsed(elapsed));
}

// 容器状态 key（server_id/容器名）是否属于指定服务器
bool IsContainerKeyOfServer(const std::string &key,
                            const std::string &server_id) {
  return key.size() > server_id.size() &&
         key.compare(0, server_id.size(), server_id) == 0 &&
         key[server_id.size()] == '/';
}

std::string ServerIdOfKey(const std::string &key) {
  const auto slash = key.find('/');
  return slash == std::string::npos ? key : key.substr(0, slash);
}

std::string ContainerNameOfKey(const std::string &key) {
  const auto slash = key.find('/');
  return slash == std::string::npos ? key : key.substr(slash + 1);
}

// 出卡日志用：模板 id → 可读卡片名（新增模板时同步）
std::string_view CardName(std::string_view template_id) {
  if (template_id == kContainerOfflineCardTemplateId) {
    return "container_offline";
  }
  if (template_id == kServerOfflineCardTemplateId) {
    return "server_offline";
  }
  if (template_id == kContainerMetricCardTemplateId) {
    return "container_metric";
  }
  if (template_id == kServerMetricCardTemplateId) {
    return "server_metric";
  }
  if (template_id == kContainerRecoveryNoteTemplateId) {
    return "container_recovery";
  }
  if (template_id == kServerRecoveryNoteTemplateId) {
    return "server_recovery";
  }
  return "unknown";
}

// 静默/过滤留痕用：非生产场地等被静默的 server_id 列表（排序保证不同
// tick 的日志可比对）
std::string JoinServerIds(const std::unordered_set<std::string> &server_ids) {
  std::vector<std::string> sorted(server_ids.begin(), server_ids.end());
  std::sort(sorted.begin(), sorted.end());
  std::string joined;
  for (const auto &server_id : sorted) {
    if (!joined.empty()) {
      joined += ",";
    }
    joined += server_id;
  }
  return joined;
}

// 托管过滤判定：server 的托管集合存在且容器工位不在其中 → 需要过滤
// （备用 VIP 工位未挂本机，其停止容器不算异常）。无托管集合（非 VIP
// 托管服务器/首 tick 前/查询失败）或容器名解析失败 → 保守不过滤；
// 空集合（备用机无活跃 VIP）→ 全部过滤。
// server_id/container_name 与容器 key（server_id/容器名）两段一一对应，
// 调用点传具名局部变量
bool IsContainerUnhosted(  // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
    const std::string &server_id, const std::string &container_name,
    const std::map<std::string, std::unordered_set<std::string>> &hosted) {
  const auto hosted_it = hosted.find(server_id);
  if (hosted_it == hosted.end()) {
    return false;
  }
  const auto parts =
      ParseNecessiContainerName(container_name, kNecessiContainerPrefix);
  if (!parts) {
    return false;
  }
  return hosted_it->second.count(parts->workstation_name) == 0;
}

// 下一个整 5 分钟网格点（分钟数 %5==0、秒=0；Asia/Shanghai 无夏令时）。
// 返回严格晚于 now 的边界：now 恰在边界上时返回下一个边界，避免
// tick 推进时（tick+1s 仍在同一 5 分钟槽内）算出同一边界导致死循环
std::chrono::system_clock::time_point NextFiveMinuteBoundary(
    std::chrono::system_clock::time_point now) {
  const time_t local_time = std::chrono::system_clock::to_time_t(now);
  std::tm tmv{};
  localtime_r(&local_time, &tmv);
  const int delta_min = (5 - tmv.tm_min % 5) % 5;
  // 60L/60L：乘法直接按 long（time_t）运算，避免 int 乘法结果隐式拓宽告警
  time_t boundary = local_time - tmv.tm_sec + delta_min * 60L;
  if (boundary <= local_time) {
    boundary += 5 * 60L;  // 当前槽起点不晚于 now：推进到下一槽
  }
  return std::chrono::system_clock::from_time_t(boundary);
}

}  // namespace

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
    // 进入异常：记录起点与迁移对；首报即异常（status==-1）也记录，
    // anomaly_from 保持 -1（卡片文案显示 UNKNOWN）
    state.anomaly_from = state.status;
    state.anomaly_to = info.status();
    state.anomaly_start = now_steady;
    state.anomaly_start_wall = std::chrono::system_clock::now();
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

    // 状态迁移：正常 = RUNNING/HEALTHY，其余（含 UNHEALTHY）为异常。
    // 异常 -> 正常恢复提示（附时长）；异常态内部迁移不告警、不重置
    // 起点。仅配置了 healthcheck 的容器会上报 HEALTHY/UNHEALTHY
    // （细分 running），无 healthcheck 的仍为 RUNNING，行为不变
    StatusState &state = container_status_[key];
    const bool is_normal = container.status() == kContainerStateRunning ||
                           container.status() == kContainerStateHealthy;
    const bool was_anomaly = state.status != -1 &&
                             state.status != kContainerStateRunning &&
                             state.status != kContainerStateHealthy;
    if (was_anomaly && is_normal) {
      if (now_steady - state.anomaly_start >= kMinAnomalyDuration) {
        container_recoveries_.push_back(
            {key, container.name(), state.status, container.status(),
             now_steady - state.anomaly_start, now_wall});
      }
    } else if (!was_anomaly && !is_normal) {
      // 首次上报即异常不告警，但记录起点供下线卡与恢复时长
      state.anomaly_from = state.status;
      state.anomaly_to = container.status();
      state.anomaly_start = now_steady;
      state.anomaly_start_wall = now_wall;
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

void AlarmRuleEngine::TickLoop() {
  auto next = NextFiveMinuteBoundary(std::chrono::system_clock::now());
  for (;;) {
    {
      std::unique_lock lock(tick_mutex_);
      if (tick_cv_.wait_until(lock, next, [this] { return tick_stopped_; })) {
        return;
      }
    }
    // 补跑循环：墙钟跳变（NTP）后补齐错过的边界；上限 24 个边界
    // （2 小时）防止大幅跳变刷屏。正常一次唤醒一个边界
    int catchup = 0;
    while (std::chrono::system_clock::now() >= next && catchup++ < 24) {
      const auto tick = next;
      std::tm tmv{};
      const time_t local_time = std::chrono::system_clock::to_time_t(tick);
      localtime_r(&local_time, &tmv);
      RunFiveMinuteTick(tick);
      if (tmv.tm_min == 0) {
        RunHourlyTick(tick);  // HH:00 两类 tick 同唤醒
      }
      next = NextFiveMinuteBoundary(tick + std::chrono::seconds(1));
      {
        std::lock_guard const lock(tick_mutex_);
        if (tick_stopped_) {
          return;
        }
      }
    }
  }
}

void AlarmRuleEngine::RunFiveMinuteTick(
    std::chrono::system_clock::time_point tick) {
  RefreshHostedWorkstations();  // DB 查询在锁外，刷新后过滤备用 VIP 容器
  // 锁内快照：当前仍异常且持续 >= 5 分钟的实体 + 排空恢复事件缓冲 +
  // 托管集合副本（过滤用）
  const auto now_steady = std::chrono::steady_clock::now();
  std::vector<OfflineEntry> container_offline;
  std::vector<OfflineEntry> server_offline;
  std::deque<RecoveryEvent> container_recoveries;
  std::deque<RecoveryEvent> server_recoveries;
  std::map<std::string, std::unordered_set<std::string>> hosted;
  std::unordered_set<std::string> offline_servers;
  std::unordered_set<std::string> silent_servers;
  {
    std::lock_guard const lock(mutex_);
    hosted = hosted_workstations_;
    // 非生产场地：其名下服务器/容器的全部告警与恢复提示静默（生产环境
    // 开关切到测试时不清状态，仅在出卡前过滤，切回生产即恢复上报）
    for (const auto &[server_id, site_id] : server_site_) {
      const auto prod_it = site_production_.find(site_id);
      if (prod_it != site_production_.end() && !prod_it->second) {
        silent_servers.insert(server_id);
      }
    }
    // 先收集满足"服务器下线卡"条件的服务器（OFFLINE 且持续 >= 5 分钟）：
    // 其名下容器全部静默——整机离线由服务器下线卡统一表达，agent 已停、
    // 帧停发导致冻结的容器状态不再重复出容器卡
    for (const auto &[server_id, state] : server_status_) {
      if (silent_servers.count(server_id) != 0) {
        continue;  // 非生产场地：服务器下线卡静默
      }
      if (state.status == SERVER_STATE_OFFLINE &&
          now_steady - state.anomaly_start >= kMinAnomalyDuration) {
        server_offline.push_back({server_id, "", state.anomaly_from,
                                  state.anomaly_to, state.anomaly_start_wall});
        offline_servers.insert(server_id);
      }
    }
    for (const auto &[key, state] : container_status_) {
      if (offline_servers.count(ServerIdOfKey(key)) != 0) {
        continue;  // 服务器已进下线卡，容器卡静默
      }
      const bool is_anomaly = state.status != kContainerStateRunning &&
                              state.status != kContainerStateHealthy;
      if (is_anomaly &&
          now_steady - state.anomaly_start >= kMinAnomalyDuration) {
        container_offline.push_back({key, ContainerNameOfKey(key),
                                     state.anomaly_from, state.anomaly_to,
                                     state.anomaly_start_wall});
      }
    }
    container_recoveries = std::move(container_recoveries_);
    container_recoveries_.clear();
    server_recoveries = std::move(server_recoveries_);
    server_recoveries_.clear();
  }

  // 静默留痕：被生产开关过滤掉的服务器名单（空则不打，避免刷日志）
  if (!silent_servers.empty()) {
    LOG(INFO) << "AlarmRuleEngine: 5min tick: " << silent_servers.size()
              << " server(s) silenced by production filter: "
              << JoinServerIds(silent_servers);
  }

  // 过滤：非生产场地（silent_servers）、非托管工位容器（备用 VIP 停止容器）
  // 或服务器已下线（整机离线由服务器下线卡覆盖），不告警、不发恢复提示
  const auto suppressed = [&](const std::string &entity,
                              const std::string &display) {
    return silent_servers.count(ServerIdOfKey(entity)) != 0 ||
           offline_servers.count(ServerIdOfKey(entity)) != 0 ||
           IsContainerUnhosted(ServerIdOfKey(entity), display, hosted);
  };
  const size_t candidates_before = container_offline.size() +
                                   container_recoveries.size() +
                                   server_recoveries.size();
  container_offline.erase(
      std::remove_if(container_offline.begin(), container_offline.end(),
                     [&](const OfflineEntry &entry) {
                       return suppressed(entry.entity, entry.display);
                     }),
      container_offline.end());
  container_recoveries.erase(
      std::remove_if(container_recoveries.begin(), container_recoveries.end(),
                     [&](const RecoveryEvent &event) {
                       return suppressed(event.entity, event.display);
                     }),
      container_recoveries.end());
  server_recoveries.erase(
      std::remove_if(server_recoveries.begin(), server_recoveries.end(),
                     [&](const RecoveryEvent &event) {
                       return silent_servers.count(event.entity) != 0;
                     }),
      server_recoveries.end());
  const size_t candidates_after = container_offline.size() +
                                  container_recoveries.size() +
                                  server_recoveries.size();
  if (candidates_after < candidates_before) {
    LOG(INFO) << "AlarmRuleEngine: 5min tick: dropped "
              << (candidates_before - candidates_after)
              << " candidate card entry(ies) (production filter / unhosted "
              << "container / offline server)";
  }

  // 锁外建卡（ServerName/ServerContextBrief 查库、Enqueue 入发送队列）
  const std::string begin = FormatWallTimeHM(tick - kFiveMinuteTick);
  const std::string end = FormatWallTimeHM(tick);

  if (!container_offline.empty()) {
    crow::json::wvalue variables;
    variables["begin_time"] = begin;
    variables["end_time"] = end;
    crow::json::wvalue::list infos;
    for (const auto &entry : container_offline) {
      crow::json::wvalue item;
      item["container_name"] = entry.display;
      item["alarm_time"] = FormatWallTime(entry.anomaly_start_wall);
      item["alarm_info"] =
          StatusChangeLine(ServerContextBrief(ServerIdOfKey(entry.entity)),
                           ContainerStateName, entry.prev, entry.next);
      infos.push_back(std::move(item));
    }
    variables["alarm_infos"] = std::move(infos);
    Enqueue(
        MakeBatchCard(kContainerOfflineCardTemplateId, std::move(variables)));
  }

  if (!server_offline.empty()) {
    crow::json::wvalue variables;
    variables["begin_time"] = begin;
    variables["end_time"] = end;
    crow::json::wvalue::list infos;
    for (const auto &entry : server_offline) {
      crow::json::wvalue item;
      item["server_name"] = ServerName(entry.entity);
      item["alarm_time"] = FormatWallTime(entry.anomaly_start_wall);
      item["alarm_info"] =
          StatusChangeLine(ServerContextBrief(entry.entity), ServerStateName,
                           entry.prev, entry.next);
      infos.push_back(std::move(item));
    }
    variables["alarm_infos"] = std::move(infos);
    Enqueue(MakeBatchCard(kServerOfflineCardTemplateId, std::move(variables)));
  }

  if (!container_recoveries.empty()) {
    crow::json::wvalue variables;
    variables["begin_time"] = begin;
    variables["end_time"] = end;
    crow::json::wvalue::list infos;
    for (const auto &event : container_recoveries) {
      crow::json::wvalue item;
      item["container_name"] = event.display;
      item["note_time"] = FormatWallTime(event.note_time);
      item["note_info"] = RecoveryNoteLine(
          ServerContextBrief(ServerIdOfKey(event.entity)), ContainerStateName,
          event.prev, event.next, event.elapsed);
      infos.push_back(std::move(item));
    }
    variables["note_infos"] = std::move(infos);
    Enqueue(
        MakeBatchCard(kContainerRecoveryNoteTemplateId, std::move(variables)));
  }

  if (!server_recoveries.empty()) {
    crow::json::wvalue variables;
    variables["begin_time"] = begin;
    variables["end_time"] = end;
    crow::json::wvalue::list infos;
    for (const auto &event : server_recoveries) {
      crow::json::wvalue item;
      item["server_name"] = ServerName(event.entity);
      item["note_time"] = FormatWallTime(event.note_time);
      item["note_info"] =
          RecoveryNoteLine(ServerContextBrief(event.entity), ServerStateName,
                           event.prev, event.next, event.elapsed);
      infos.push_back(std::move(item));
    }
    variables["note_infos"] = std::move(infos);
    Enqueue(MakeBatchCard(kServerRecoveryNoteTemplateId, std::move(variables)));
  }
}

void AlarmRuleEngine::RunHourlyTick(
    std::chrono::system_clock::time_point tick) {
  // 锁内消费小时窗口（整点出卡后清空）；consecutive 计数不清——仍在
  // 超限的实体下一帧继续刷新新小时窗口
  std::map<std::string, MetricWindowRecord> container_window;
  std::map<std::string, MetricWindowRecord> server_mem_window;
  std::map<std::string, MetricWindowRecord> server_disk_window;
  std::map<std::string, std::unordered_set<std::string>> hosted;
  std::unordered_set<std::string> offline_servers;
  std::unordered_set<std::string> silent_servers;
  {
    std::lock_guard const lock(mutex_);
    hosted = hosted_workstations_;
    // 非生产场地：其名下服务器/容器的指标告警同样静默
    for (const auto &[server_id, site_id] : server_site_) {
      const auto prod_it = site_production_.find(site_id);
      if (prod_it != site_production_.end() && !prod_it->second) {
        silent_servers.insert(server_id);
      }
    }
    // 已进入服务器下线卡（OFFLINE 且持续 >= 5 分钟）的服务器：其容器
    // 窗口记录同样静默（整机离线由服务器下线卡统一表达）
    const auto now_steady = std::chrono::steady_clock::now();
    for (const auto &[server_id, state] : server_status_) {
      if (state.status == SERVER_STATE_OFFLINE &&
          now_steady - state.anomaly_start >= kMinAnomalyDuration) {
        offline_servers.insert(server_id);
      }
    }
    container_window = std::move(container_memory_window_);
    container_memory_window_.clear();
    server_mem_window = std::move(server_memory_window_);
    server_memory_window_.clear();
    server_disk_window = std::move(server_disk_window_);
    server_disk_window_.clear();
  }

  const std::string begin = FormatWallTimeHM(tick - kOneHour);
  const std::string end = FormatWallTimeHM(tick);

  // 静默/过滤留痕：本小时窗口内被丢掉、不出卡的记录数
  size_t dropped_metrics = 0;

  // 容器异常指标卡：每容器一条，最新一次达标记录（过滤非托管工位与
  // 已下线服务器的容器）
  {
    crow::json::wvalue::list infos;
    for (const auto &[key, record] : container_window) {
      if (silent_servers.count(ServerIdOfKey(key)) != 0 ||
          offline_servers.count(ServerIdOfKey(key)) != 0 ||
          IsContainerUnhosted(ServerIdOfKey(key), ContainerNameOfKey(key),
                              hosted)) {
        ++dropped_metrics;
        continue;
      }
      crow::json::wvalue item;
      item["container_name"] = ContainerNameOfKey(key);
      item["alarm_time"] = FormatWallTime(record.alarm_time);
      item["alarm_info"] =
          MemoryLine(ServerContextBrief(ServerIdOfKey(key)), record.percent);
      infos.push_back(std::move(item));
    }
    if (!infos.empty()) {
      crow::json::wvalue variables;
      variables["begin_time"] = begin;
      variables["end_time"] = end;
      variables["alarm_infos"] = std::move(infos);
      Enqueue(
          MakeBatchCard(kContainerMetricCardTemplateId, std::move(variables)));
    }
  }

  // 服务器异常指标卡：按 server_id 合并内存+磁盘窗口——同时超限合并为
  // 同一条 alarm_info（换行分行），alarm_time 取两者较晚者
  std::set<std::string> server_ids;
  for (const auto &[id, record] : server_mem_window) {
    server_ids.insert(id);
  }
  for (const auto &[id, record] : server_disk_window) {
    server_ids.insert(id);
  }
  if (!server_ids.empty()) {
    crow::json::wvalue variables;
    variables["begin_time"] = begin;
    variables["end_time"] = end;
    crow::json::wvalue::list infos;
    for (const auto &server_id : server_ids) {
      if (silent_servers.count(server_id) != 0) {
        ++dropped_metrics;  // 非生产场地：服务器指标卡静默
        continue;
      }
      const std::string ctx = ServerContextBrief(server_id);
      const auto mem_it = server_mem_window.find(server_id);
      const auto disk_it = server_disk_window.find(server_id);
      std::string alarm_info;
      std::chrono::system_clock::time_point alarm_time{};
      if (mem_it != server_mem_window.end()) {
        alarm_info = MemoryLine(ctx, mem_it->second.percent);
        alarm_time = mem_it->second.alarm_time;
      }
      if (disk_it != server_disk_window.end()) {
        if (!alarm_info.empty()) {
          alarm_info += "\n";
        }
        alarm_info += DiskLine(ctx, disk_it->second.percent);
        if (alarm_time < disk_it->second.alarm_time) {
          alarm_time = disk_it->second.alarm_time;
        }
      }
      crow::json::wvalue item;
      item["server_name"] = ServerName(server_id);
      item["alarm_time"] = FormatWallTime(alarm_time);
      item["alarm_info"] = alarm_info;
      infos.push_back(std::move(item));
    }
    // 全部条目被过滤（如非生产场地）时不能出空卡：server_ids 是过滤前的
    // 集合，此处必须按过滤后的 infos 判定（同容器指标卡）
    if (!infos.empty()) {
      variables["alarm_infos"] = std::move(infos);
      Enqueue(MakeBatchCard(kServerMetricCardTemplateId, std::move(variables)));
    }
  }

  // 静默留痕：被生产开关过滤掉的服务器与丢弃的窗口记录数（空则不打）
  if (!silent_servers.empty() || dropped_metrics > 0) {
    LOG(INFO) << "AlarmRuleEngine: hourly tick: " << silent_servers.size()
              << " server(s) silenced by production filter: "
              << JoinServerIds(silent_servers) << ", dropped "
              << dropped_metrics << " metric record(s)";
  }
}

std::string AlarmRuleEngine::ServerName(const std::string &server_id) {
  ServerInfo info;
  if (server_dao_.GetById(server_id, info)) {
    return info.name();
  }
  return server_id;
}

// 卡片 alarm_info 用的单行上下文（场地/服务器/IP），
// 避免跨场地同名服务器/容器时无法定位
std::string AlarmRuleEngine::ServerContextBrief(const std::string &server_id) {
  ServerInfo info;
  if (server_dao_.GetById(server_id, info)) {
    return absl::StrFormat("%s/%s(%s)", info.site_name(), info.name(),
                           info.ip());
  }
  return server_id;
}

void AlarmRuleEngine::Enqueue(FeishuCardTemplate card) {
  {
    std::lock_guard const lock(queue_mutex_);
    queue_.push_back(std::move(card));
  }
  queue_cv_.notify_one();
}

void AlarmRuleEngine::WorkerLoop() {
  for (;;) {
    FeishuCardTemplate card;
    {
      std::unique_lock lock(queue_mutex_);
      queue_cv_.wait(lock, [this] { return stopped_ || !queue_.empty(); });
      if (queue_.empty()) {
        if (stopped_) {
          return;
        }
        continue;
      }
      card = std::move(queue_.front());
      queue_.pop_front();
    }
    // 出卡留痕：哪张卡、发没发出去（现网靠这一行判断是哪个场地的哪类告警）
    if (reporter_.SendCardTemplate(card)) {
      LOG(INFO) << "AlarmRuleEngine: card sent: " << CardName(card.template_id)
                << " (template_id=" << card.template_id << ")";
    } else {
      LOG(WARNING) << "AlarmRuleEngine: card send failed: "
                   << CardName(card.template_id)
                   << " (template_id=" << card.template_id << ")";
    }
  }
}

}  // namespace greenseer
