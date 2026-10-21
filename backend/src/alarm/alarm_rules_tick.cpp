#include <absl/log/log.h>
#include <absl/strings/str_format.h>

#include <algorithm>
#include <chrono>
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

#include "alarm/alarm_cards.hpp"
#include "alarm/alarm_reporter.hpp"
#include "alarm_rules.hpp"
#include "crow/json.h"
#include "db/server_dao.hpp"
#include "server_http.pb.h"
#include "server_util.pb.h"

namespace greenseer {

namespace {

// tick 聚合窗口
constexpr auto kFiveMinuteTick = std::chrono::minutes(5);
constexpr auto kOneHour = std::chrono::hours(1);
// 飞书卡片模板 id/版本：8 张卡片模板（下线/指标告警/恢复提示 ×
// 服务器/容器 + 整点下线汇总 × 服务器/容器）。模板变量见 alarm_rule 新规：
//   告警卡 = begin_time + end_time + alarm_infos[]（alarm_time +
//   alarm_info + server_name/container_name）
//   恢复卡 = begin_time + end_time + note_infos[]（note_time +
//   note_info + server_name/container_name）
//   下线汇总卡 = begin_time + end_time + server_infos[]/container_infos[]
//   （alarm_time + site_name + server_name/container_name）
constexpr std::string_view kContainerOfflineCardTemplateId = "AAqTftrvcXVZw";
constexpr std::string_view kServerOfflineCardTemplateId = "AAqTftyBviHlD";
constexpr std::string_view kContainerMetricCardTemplateId = "AAqTfeiviMHy2";
constexpr std::string_view kServerMetricCardTemplateId = "AAqTfdE6BBzs2";
constexpr std::string_view kContainerRecoveryNoteTemplateId = "AAqTftFKVmUKL";
constexpr std::string_view kServerRecoveryNoteTemplateId = "AAqTfNO2NiML9";
constexpr std::string_view kServerOfflineSummaryCardTemplateId =
    "AAqLHlEcwkurN";
constexpr std::string_view kContainerOfflineSummaryCardTemplateId =
    "AAqL0fy2N94mh";
constexpr std::string_view kCardTemplateVersion = "1.0.3";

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
  if (template_id == kServerOfflineSummaryCardTemplateId) {
    return "server_offline_summary";
  }
  if (template_id == kContainerOfflineSummaryCardTemplateId) {
    return "container_offline_summary";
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
  // 锁内快照：状态变化类出卡候选（新满足持续 >= 5 分钟条件的异常实体，
  // 每段异常只出一次下线卡）+ 排空恢复事件缓冲 + 托管集合副本（过滤用）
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
    SnapshotFilters(hosted, silent_servers, offline_servers);
    // 满足下线卡条件的服务器（offline_servers）：下线卡只报状态变化，
    // 每段异常仅发一次（anomaly_card_sent 标记），持续异常期间不重复；
    // offline_servers 与是否已发卡无关，整机离线期间容器一直静默——
    // 整机离线由服务器下线卡统一表达，agent 已停、帧停发导致冻结的
    // 容器状态不再重复出容器卡
    for (auto &[server_id, state] : server_status_) {
      if (silent_servers.count(server_id) != 0) {
        continue;  // 非生产场地：服务器下线卡静默
      }
      if (offline_servers.count(server_id) != 0 && !state.anomaly_card_sent) {
        state.anomaly_card_sent = true;
        server_offline.push_back({server_id, "", state.anomaly_from,
                                  state.anomaly_to, state.anomaly_start_wall});
      }
    }
    for (auto &[key, state] : container_status_) {
      if (offline_servers.count(ServerIdOfKey(key)) != 0) {
        continue;  // 服务器已进下线卡，容器卡静默
      }
      if (IsContainerAnomaly(state.status) &&
          now_steady - state.anomaly_start >= kMinAnomalyDuration &&
          !state.anomaly_card_sent) {
        state.anomaly_card_sent = true;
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

  {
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
    EnqueueBatchCard(kContainerOfflineCardTemplateId, "alarm_infos", begin, end,
                     std::move(infos));
  }

  {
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
    EnqueueBatchCard(kServerOfflineCardTemplateId, "alarm_infos", begin, end,
                     std::move(infos));
  }

  {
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
    EnqueueBatchCard(kContainerRecoveryNoteTemplateId, "note_infos", begin, end,
                     std::move(infos));
  }

  {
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
    EnqueueBatchCard(kServerRecoveryNoteTemplateId, "note_infos", begin, end,
                     std::move(infos));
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
  std::vector<DownSummaryEntry> server_down;
  std::vector<DownSummaryEntry> container_down;
  {
    std::lock_guard const lock(mutex_);
    SnapshotFilters(hosted, silent_servers, offline_servers);
    // 下线汇总快照：当前 map 中所有 OFFLINE 的服务器与异常态的容器
    // （无持续时间门槛，整点全量视图；过滤在建卡时进行）
    for (const auto &[server_id, state] : server_status_) {
      if (state.status == SERVER_STATE_OFFLINE) {
        server_down.push_back({server_id, "", state.anomaly_start_wall});
      }
    }
    for (const auto &[key, state] : container_status_) {
      if (IsContainerAnomaly(state.status)) {
        container_down.push_back(
            {key, ContainerNameOfKey(key), state.anomaly_start_wall});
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
  size_t dropped_summary = 0;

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
    EnqueueBatchCard(kContainerMetricCardTemplateId, "alarm_infos", begin, end,
                     std::move(infos));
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
    // 集合，由 EnqueueBatchCard 按过滤后的 infos 判定
    EnqueueBatchCard(kServerMetricCardTemplateId, "alarm_infos", begin, end,
                     std::move(infos));
  }

  // 服务器下线汇总卡：整点快照当前仍 OFFLINE 的服务器（5 分钟 tick 的
  // 状态变化卡只报一次，这里补"当前谁还在下线"的全量视图）
  {
    crow::json::wvalue::list infos;
    for (const auto &entry : server_down) {
      if (silent_servers.count(entry.entity) != 0) {
        ++dropped_summary;  // 非生产场地：下线汇总卡同样静默
        continue;
      }
      const ServerDisplayInfo display = ServerDisplay(entry.entity);
      crow::json::wvalue item;
      item["server_name"] = display.name;
      item["alarm_time"] = FormatWallTime(entry.anomaly_start_wall);
      item["site_name"] = display.site_name;
      infos.push_back(std::move(item));
    }
    EnqueueBatchCard(kServerOfflineSummaryCardTemplateId, "server_infos", begin,
                     end, std::move(infos));
  }

  // 容器下线汇总卡：整点快照当前仍异常的容器。过滤与容器指标卡一致：
  // 非生产场地 / 服务器已下线（整机离线由服务器下线汇总统一表达）/
  // 非托管工位
  {
    crow::json::wvalue::list infos;
    for (const auto &entry : container_down) {
      const std::string server_id = ServerIdOfKey(entry.entity);
      if (silent_servers.count(server_id) != 0 ||
          offline_servers.count(server_id) != 0 ||
          IsContainerUnhosted(server_id, entry.display, hosted)) {
        ++dropped_summary;
        continue;
      }
      const ServerDisplayInfo display = ServerDisplay(server_id);
      crow::json::wvalue item;
      item["site_name"] = display.site_name;
      item["server_name"] = display.name;
      item["container_name"] = entry.display;
      item["alarm_time"] = FormatWallTime(entry.anomaly_start_wall);
      infos.push_back(std::move(item));
    }
    EnqueueBatchCard(kContainerOfflineSummaryCardTemplateId, "container_infos",
                     begin, end, std::move(infos));
  }

  // 静默留痕：被生产开关过滤掉的服务器与丢弃的记录数（空则不打）
  if (!silent_servers.empty() || dropped_metrics > 0 || dropped_summary > 0) {
    LOG(INFO) << "AlarmRuleEngine: hourly tick: " << silent_servers.size()
              << " server(s) silenced by production filter: "
              << JoinServerIds(silent_servers) << ", dropped "
              << dropped_metrics << " metric record(s), " << dropped_summary
              << " summary entry(ies)";
  }
}

// 锁内过滤上下文快照：调用方须持有 mutex_（两个 tick 的锁内首步）
void AlarmRuleEngine::SnapshotFilters(
    std::map<std::string, std::unordered_set<std::string>> &hosted,
    std::unordered_set<std::string> &silent_servers,
    std::unordered_set<std::string> &offline_servers) {
  hosted = hosted_workstations_;
  // 非生产场地：其名下服务器/容器的告警静默（生产环境开关切到测试时
  // 不清状态，仅在出卡前过滤，切回生产即恢复上报）
  for (const auto &[server_id, site_id] : server_site_) {
    const auto prod_it = site_production_.find(site_id);
    if (prod_it != site_production_.end() && !prod_it->second) {
      silent_servers.insert(server_id);
    }
  }
  // 满足下线卡条件的服务器：其容器全部静默——整机离线由服务器下线卡
  // 统一表达，agent 已停、帧停发导致冻结的容器状态不重复出卡
  const auto now_steady = std::chrono::steady_clock::now();
  for (const auto &[server_id, state] : server_status_) {
    if (state.status == SERVER_STATE_OFFLINE &&
        now_steady - state.anomaly_start >= kMinAnomalyDuration) {
      offline_servers.insert(server_id);
    }
  }
}

// 批量卡片装配+入队：infos 为空则不发空卡（无符合条件的实体不发卡）
void AlarmRuleEngine::EnqueueBatchCard(std::string_view template_id,
                                       const std::string &infos_key,
                                       const std::string &begin,
                                       const std::string &end,
                                       crow::json::wvalue::list infos) {
  if (infos.empty()) {
    return;
  }
  crow::json::wvalue variables;
  variables["begin_time"] = begin;
  variables["end_time"] = end;
  variables[infos_key] = std::move(infos);
  Enqueue(MakeBatchCard(template_id, std::move(variables)));
}

std::string AlarmRuleEngine::ServerName(const std::string &server_id) {
  return ServerDisplay(server_id).name;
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

// 下线汇总卡展示信息（server_name/site_name 分列）：查询失败回退
// server_id/空 site
AlarmRuleEngine::ServerDisplayInfo AlarmRuleEngine::ServerDisplay(
    const std::string &server_id) {
  ServerInfo info;
  if (server_dao_.GetById(server_id, info)) {
    return {info.name(), info.site_name()};
  }
  return {server_id, ""};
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
