#include "alarm_rules.hpp"

#include <absl/log/log.h>
#include <absl/strings/str_format.h>

#include <chrono>
#include <cstdint>
#include <ctime>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>

#include "alarm/alarm_reporter.hpp"
#include "container_status_mqtt.pb.h"
#include "crow/json.h"
#include "db/server_dao.hpp"
#include "mqtt/topic_util.hpp"
#include "server_http.pb.h"
#include "server_status_mqtt.pb.h"
#include "server_util.pb.h"

namespace greenseer {

namespace {

// 告警规则阈值（百分比）
constexpr double kMemoryThresholdPercent = 90.0;
constexpr double kDiskThresholdPercent = 85.0;
// 连续超限上报次数（内存/磁盘帧 3s、容器帧 5s 周期）
constexpr int kConsecutiveThreshold = 3;
// docker ContainerState（见 container_status_mqtt.proto 注释），2 = RUNNING
constexpr int32_t kContainerStateRunning = 2;
// running 的 healthcheck 细分（agent 仅对配置了 healthcheck 的容器上报），
// 8 = HEALTHY 视为正常，9 = UNHEALTHY 落入异常（非 RUNNING 分支）
constexpr int32_t kContainerStateHealthy = 8;
// 飞书卡片模板 id/版本：告警与恢复各用一套，服务器与容器各一套。
// 告警模板变量 = server_name 或 container_name + alarm_time + alarm_info；
// 恢复提示模板变量 = server_name 或 container_name + recover_time +
// note_info
constexpr std::string_view kServerCardTemplateId = "AAqP5sawPhGwl";
constexpr std::string_view kContainerCardTemplateId = "AAqP5fda1OSau";
constexpr std::string_view kServerRecoveryCardTemplateId = "AAqTO2JLr74DQ";
constexpr std::string_view kContainerRecoveryCardTemplateId = "AAqTO22k0IEJM";
constexpr std::string_view kCardTemplateVersion = "1.0.0";

// 卡片模板的 alarm_time 用 "YYYY-MM-DD HH:MM:SS" 格式（与告警文案的
// GetCurrentTimeString 下划线+毫秒格式区分）
std::string CurrentTimeForCard() {
  const auto now =
      std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
  std::tm tm_buf{};
  localtime_r(&now, &tm_buf);
  return absl::StrFormat("%04d-%02d-%02d %02d:%02d:%02d", tm_buf.tm_year + 1900,
                         tm_buf.tm_mon + 1, tm_buf.tm_mday, tm_buf.tm_hour,
                         tm_buf.tm_min, tm_buf.tm_sec);
}

// 异常持续时长文案：<60s 显示秒，否则 分+秒（恢复记录用）
std::string FormatElapsed(std::chrono::steady_clock::duration elapsed) {
  const auto total_seconds =
      std::chrono::duration_cast<std::chrono::seconds>(elapsed).count();
  if (total_seconds < 60) {
    return absl::StrFormat("%lld 秒", total_seconds);
  }
  return absl::StrFormat("%lld 分 %02lld 秒", total_seconds / 60,
                         total_seconds % 60);
}

// 卡片模板时间字段：告警模板 alarm_time / 恢复模板 recover_time。
// 用枚举与 template_id（string_view）区分类型，避免传参易位
enum class CardTimeField : std::uint8_t {
  kAlarmTime,
  kRecoverTime,
};

const char *CardTimeFieldName(CardTimeField field) {
  switch (field) {
    case CardTimeField::kAlarmTime:
      return "alarm_time";
    case CardTimeField::kRecoverTime:
      return "recover_time";
    default:
      return "alarm_time";  // 防御：未来新增枚举值时兜底
  }
}

// 组装卡片模板消息：variables 已按告警类型填好业务字段，
// 统一填充时间字段与模板 id/版本
FeishuCardTemplate MakeAlarmCard(std::string_view template_id,
                                 CardTimeField time_field,
                                 crow::json::wvalue variables) {
  variables[CardTimeFieldName(time_field)] = CurrentTimeForCard();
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

// 容器状态 key（server_id/容器名）是否属于指定服务器
bool IsContainerKeyOfServer(const std::string &key,
                            const std::string &server_id) {
  return key.size() > server_id.size() &&
         key.compare(0, server_id.size(), server_id) == 0 &&
         key[server_id.size()] == '/';
}

}  // namespace

AlarmRuleEngine::AlarmRuleEngine(AlarmReporter &reporter, ServerDao &server_dao,
                                 std::chrono::seconds cooldown)
    : reporter_(reporter),
      server_dao_(server_dao),
      cooldown_(cooldown.count() < 0 ? std::chrono::seconds(0) : cooldown),
      worker_([this] { WorkerLoop(); }) {
  if (cooldown.count() < 0) {
    LOG(WARNING) << "AlarmRuleEngine: negative cooldown clamped to 0s";
  }
  if (cooldown_.count() == 0) {
    LOG(WARNING) << "AlarmRuleEngine: cooldown disabled, continuously "
                    "exceeding targets will alarm on every report frame";
  }
}

AlarmRuleEngine::~AlarmRuleEngine() {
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
  const auto now = std::chrono::steady_clock::now();
  StatusState &state = server_status_[server_id];
  // 异常态 = 非 ONLINE（含 SLEEPING）；恢复 = 回到 ONLINE
  const bool was_anomaly =
      state.status != -1 && state.status != SERVER_STATE_ONLINE;
  const bool is_anomaly = info.status() != SERVER_STATE_ONLINE;
  if (was_anomaly && !is_anomaly) {
    // 恢复：非 ONLINE -> ONLINE，附异常持续时长
    Enqueue(ServerRecoveryCard(server_id, state.status, info.status(),
                               now - state.anomaly_start));
  } else if (!was_anomaly && is_anomaly) {
    // 进入异常态：首次上报即异常不告警，但记录起点供恢复时长
    state.anomaly_start = now;
    if (state.status != -1) {
      Enqueue(ServerStatusAlarmCard(server_id, state.status, info.status()));
    }
  }
  // 异常态内部迁移（如 OFFLINE<->SLEEPING）不告警、不重置起点
  state.status = info.status();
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
  EvaluateThreshold(exceeded, server_memory_[server_id],
                    std::chrono::steady_clock::now(), [&] {
                      const long double percent =
                          static_cast<long double>(report.used_bytes()) *
                          100.0L /
                          static_cast<long double>(report.total_bytes());
                      Enqueue(ServerMemoryAlarmCard(server_id, percent));
                    });
}

void AlarmRuleEngine::HandleServerDisk(const std::string &server_id,
                                       const ServerDiskReport &report) {
  // total==0 视为缺数据：按未达标处理，中断"连续"计数
  const bool exceeded =
      report.total_bytes() > 0 &&
      static_cast<long double>(report.used_bytes()) * 100.0L /
              static_cast<long double>(report.total_bytes()) >=
          kDiskThresholdPercent;
  EvaluateThreshold(
      exceeded, server_disk_[server_id], std::chrono::steady_clock::now(), [&] {
        const long double percent =
            static_cast<long double>(report.used_bytes()) * 100.0L /
            static_cast<long double>(report.total_bytes());
        Enqueue(ServerDiskAlarmCard(server_id, percent));
      });
}

void AlarmRuleEngine::HandleContainers(const std::string &server_id,
                                       const ContainerStatusReport &report) {
  std::unordered_set<std::string> seen;
  seen.reserve(report.containers_size());
  for (const auto &container : report.containers()) {
    const std::string key = server_id + "/" + container.name();
    seen.insert(key);
    const auto now = std::chrono::steady_clock::now();

    // 内存阈值：limit==0 视为缺数据（非运行态/采集失败），中断连续计数
    const bool exceeded =
        container.memory_limit_bytes() > 0 &&
        static_cast<long double>(container.memory_used_bytes()) * 100.0L /
                static_cast<long double>(container.memory_limit_bytes()) >=
            kMemoryThresholdPercent;
    EvaluateThreshold(exceeded, container_memory_[key], now, [&] {
      const long double percent =
          static_cast<long double>(container.memory_used_bytes()) * 100.0L /
          static_cast<long double>(container.memory_limit_bytes());
      Enqueue(ContainerMemoryAlarmCard(container.name(), percent, server_id));
    });

    // 状态迁移：RUNNING/HEALTHY -> 其他（含 UNHEALTHY）异常告警；其他 ->
    // RUNNING/HEALTHY 恢复记录（附异常时长）。异常态内部迁移不告警、
    // 不重置起点。仅配置了 healthcheck 的容器会上报 HEALTHY/UNHEALTHY
    // （细分 running），无 healthcheck 的仍为 RUNNING，行为不变
    StatusState &state = container_status_[key];
    const bool was_anomaly = state.status != -1 &&
                             state.status != kContainerStateRunning &&
                             state.status != kContainerStateHealthy;
    const bool is_anomaly = container.status() != kContainerStateRunning &&
                            container.status() != kContainerStateHealthy;
    if (was_anomaly && !is_anomaly) {
      Enqueue(ContainerRecoveryCard(container.name(), state.status,
                                    container.status(), server_id,
                                    now - state.anomaly_start));
    } else if (!was_anomaly && is_anomaly) {
      // 首次上报即异常不告警，但记录起点供恢复时长
      state.anomaly_start = now;
      if (state.status != -1) {
        Enqueue(ContainerStatusAlarmCard(container.name(), state.status,
                                         container.status(), server_id));
      }
    }
    state.status = container.status();
  }

  // 本帧未出现的容器（已从 docker 移除）：丢弃状态且不告警——服务器
  // 离线由服务器状态规则覆盖，避免 agent 重启/列表窗口抖动告警风暴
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

void AlarmRuleEngine::EvaluateThreshold(
    bool exceeded, ThresholdState &state,
    std::chrono::steady_clock::time_point now,
    const std::function<void()> &notify) {
  if (exceeded) {
    if (state.consecutive < kConsecutiveThreshold) {
      ++state.consecutive;
    }
    // 无边沿触发：满 3 次且不在冷却中即发。冷却期内 consecutive 保持
    // 满值，每帧重试，冷却结束后的下一帧立即补发——持续超限期间按
    // 冷却周期重复告警
    if (state.consecutive == kConsecutiveThreshold &&
        now - state.last_alarm >= cooldown_) {
      state.last_alarm = now;
      notify();
    }
  } else {
    state.consecutive = 0;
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

FeishuCardTemplate AlarmRuleEngine::ServerMemoryAlarmCard(
    const std::string &server_id, long double percent) {
  // 模板变量：server_name/alarm_time/alarm_info；场地与 IP 并入
  // alarm_info，crow::json::wvalue 序列化保证字段值转义正确
  crow::json::wvalue variables;
  variables["server_name"] = ServerName(server_id);
  variables["alarm_info"] = absl::StrFormat(
      "%s: 内存使用率 %.1Lf%%（阈值 %.0Lf%%），连续 %d 次上报超限",
      ServerContextBrief(server_id), percent, kMemoryThresholdPercent,
      kConsecutiveThreshold);
  return MakeAlarmCard(kServerCardTemplateId, CardTimeField::kAlarmTime,
                       std::move(variables));
}

FeishuCardTemplate AlarmRuleEngine::ServerDiskAlarmCard(
    const std::string &server_id, long double percent) {
  crow::json::wvalue variables;
  variables["server_name"] = ServerName(server_id);
  variables["alarm_info"] = absl::StrFormat(
      "%s: 磁盘使用率 %.1Lf%%（阈值 %.0Lf%%），连续 %d 次上报超限",
      ServerContextBrief(server_id), percent, kDiskThresholdPercent,
      kConsecutiveThreshold);
  return MakeAlarmCard(kServerCardTemplateId, CardTimeField::kAlarmTime,
                       std::move(variables));
}

FeishuCardTemplate AlarmRuleEngine::ServerStatusAlarmCard(
    const std::string &server_id, int prev, int next) {
  crow::json::wvalue variables;
  variables["server_name"] = ServerName(server_id);
  variables["alarm_info"] =
      absl::StrFormat("%s: 状态变化 %s -> %s", ServerContextBrief(server_id),
                      ServerStateName(prev), ServerStateName(next));
  return MakeAlarmCard(kServerCardTemplateId, CardTimeField::kAlarmTime,
                       std::move(variables));
}

FeishuCardTemplate AlarmRuleEngine::ContainerMemoryAlarmCard(
    const std::string &container_name, long double percent,
    const std::string &server_id) {
  // 模板变量：container_name/alarm_time/alarm_info；服务器上下文并入
  // alarm_info，跨场地同容器名时仍可定位
  crow::json::wvalue variables;
  variables["container_name"] = container_name;
  variables["alarm_info"] = absl::StrFormat(
      "%s: 内存使用率 %.1Lf%%（阈值 %.0Lf%%），连续 %d 次上报超限",
      ServerContextBrief(server_id), percent, kMemoryThresholdPercent,
      kConsecutiveThreshold);
  return MakeAlarmCard(kContainerCardTemplateId, CardTimeField::kAlarmTime,
                       std::move(variables));
}

FeishuCardTemplate AlarmRuleEngine::ContainerStatusAlarmCard(
    const std::string &container_name, int prev, int next,
    const std::string &server_id) {
  crow::json::wvalue variables;
  variables["container_name"] = container_name;
  variables["alarm_info"] =
      absl::StrFormat("%s: 状态变化 %s -> %s", ServerContextBrief(server_id),
                      ContainerStateName(prev), ContainerStateName(next));
  return MakeAlarmCard(kContainerCardTemplateId, CardTimeField::kAlarmTime,
                       std::move(variables));
}

FeishuCardTemplate AlarmRuleEngine::ServerRecoveryCard(
    const std::string &server_id, int prev, int next,
    std::chrono::steady_clock::duration elapsed) {
  // 恢复提示模板变量：server_name + recover_time + note_info
  crow::json::wvalue variables;
  variables["server_name"] = ServerName(server_id);
  variables["note_info"] = absl::StrFormat(
      "%s: 状态变化 %s -> %s, 异常持续 %s", ServerContextBrief(server_id),
      ServerStateName(prev), ServerStateName(next), FormatElapsed(elapsed));
  return MakeAlarmCard(kServerRecoveryCardTemplateId,
                       CardTimeField::kRecoverTime, std::move(variables));
}

FeishuCardTemplate AlarmRuleEngine::ContainerRecoveryCard(
    const std::string &container_name, int prev, int next,
    const std::string &server_id, std::chrono::steady_clock::duration elapsed) {
  // 恢复提示模板变量：container_name + recover_time + note_info
  crow::json::wvalue variables;
  variables["container_name"] = container_name;
  variables["note_info"] =
      absl::StrFormat("%s: 状态变化 %s -> %s, 异常持续 %s",
                      ServerContextBrief(server_id), ContainerStateName(prev),
                      ContainerStateName(next), FormatElapsed(elapsed));
  return MakeAlarmCard(kContainerRecoveryCardTemplateId,
                       CardTimeField::kRecoverTime, std::move(variables));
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
    if (!reporter_.SendCardTemplate(card)) {
      LOG(WARNING) << "AlarmRuleEngine: feishu card alarm send failed";
    }
  }
}

}  // namespace greenseer
