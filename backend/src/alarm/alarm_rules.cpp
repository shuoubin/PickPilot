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
// 飞书告警卡片模板 id/版本：服务器与容器各用一套模板，
// 模板变量 = server_name 或 container_name + alarm_time + alarm_info
constexpr std::string_view kServerCardTemplateId = "AAqP5sawPhGwl";
constexpr std::string_view kContainerCardTemplateId = "AAqP5fda1OSau";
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

// 组装卡片模板消息：variables 已按告警类型填好业务字段，
// 统一填充 alarm_time 与模板 id/版本
FeishuCardTemplate MakeAlarmCard(std::string_view template_id,
                                 crow::json::wvalue variables) {
  variables["alarm_time"] = CurrentTimeForCard();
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

AlarmRuleEngine::AlarmRuleEngine(AlarmReporter &reporter, ServerDao &server_dao)
    : reporter_(reporter),
      server_dao_(server_dao),
      worker_([this] { WorkerLoop(); }) {}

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
  int &prev = server_status_[server_id];
  // 仅 ONLINE -> 非 ONLINE 迁移告警；首次上报即非 ONLINE 不算迁移
  if (prev == SERVER_STATE_ONLINE && info.status() != SERVER_STATE_ONLINE) {
    Enqueue(ServerStatusAlarmCard(server_id, prev, info.status()));
  }
  prev = info.status();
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
  EvaluateThreshold(exceeded, server_memory_[server_id], [&] {
    const long double percent = static_cast<long double>(report.used_bytes()) *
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
  EvaluateThreshold(exceeded, server_disk_[server_id], [&] {
    const long double percent = static_cast<long double>(report.used_bytes()) *
                                100.0L /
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

    // 内存阈值：limit==0 视为缺数据（非运行态/采集失败），中断连续计数
    const bool exceeded =
        container.memory_limit_bytes() > 0 &&
        static_cast<long double>(container.memory_used_bytes()) * 100.0L /
                static_cast<long double>(container.memory_limit_bytes()) >=
            kMemoryThresholdPercent;
    EvaluateThreshold(exceeded, container_memory_[key], [&] {
      const long double percent =
          static_cast<long double>(container.memory_used_bytes()) * 100.0L /
          static_cast<long double>(container.memory_limit_bytes());
      Enqueue(ContainerMemoryAlarmCard(container.name(), percent, server_id));
    });

    // 状态迁移：RUNNING -> 非 RUNNING
    int &prev = container_status_[key];
    if (prev == kContainerStateRunning &&
        container.status() != kContainerStateRunning) {
      Enqueue(ContainerStatusAlarmCard(container.name(), prev,
                                       container.status(), server_id));
    }
    prev = container.status();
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

void AlarmRuleEngine::EvaluateThreshold(bool exceeded, ThresholdState &state,
                                        const std::function<void()> &notify) {
  if (exceeded) {
    if (state.consecutive < kConsecutiveThreshold) {
      ++state.consecutive;
    }
    if (state.consecutive == kConsecutiveThreshold && !state.alarming) {
      state.alarming = true;
      notify();
    }
  } else {
    state.consecutive = 0;
    state.alarming = false;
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
  return MakeAlarmCard(kServerCardTemplateId, std::move(variables));
}

FeishuCardTemplate AlarmRuleEngine::ServerDiskAlarmCard(
    const std::string &server_id, long double percent) {
  crow::json::wvalue variables;
  variables["server_name"] = ServerName(server_id);
  variables["alarm_info"] = absl::StrFormat(
      "%s: 磁盘使用率 %.1Lf%%（阈值 %.0Lf%%），连续 %d 次上报超限",
      ServerContextBrief(server_id), percent, kDiskThresholdPercent,
      kConsecutiveThreshold);
  return MakeAlarmCard(kServerCardTemplateId, std::move(variables));
}

FeishuCardTemplate AlarmRuleEngine::ServerStatusAlarmCard(
    const std::string &server_id, int prev, int next) {
  crow::json::wvalue variables;
  variables["server_name"] = ServerName(server_id);
  variables["alarm_info"] =
      absl::StrFormat("%s: 状态变化 %s -> %s", ServerContextBrief(server_id),
                      ServerStateName(prev), ServerStateName(next));
  return MakeAlarmCard(kServerCardTemplateId, std::move(variables));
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
  return MakeAlarmCard(kContainerCardTemplateId, std::move(variables));
}

FeishuCardTemplate AlarmRuleEngine::ContainerStatusAlarmCard(
    const std::string &container_name, int prev, int next,
    const std::string &server_id) {
  crow::json::wvalue variables;
  variables["container_name"] = container_name;
  variables["alarm_info"] =
      absl::StrFormat("%s: 状态变化 %s -> %s", ServerContextBrief(server_id),
                      ContainerStateName(prev), ContainerStateName(next));
  return MakeAlarmCard(kContainerCardTemplateId, std::move(variables));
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
