#include "alarm/alarm_cards.hpp"

#include <absl/strings/str_format.h>

#include <chrono>
#include <cstdint>
#include <ctime>
#include <map>
#include <string>
#include <string_view>
#include <unordered_set>

#include "necessi_container_name.hpp"
#include "server_util.pb.h"

namespace greenseer {

namespace {

// 容器名前缀（与 agent 默认 --necessi_container_prefix 一致；后端无
// 该 flag，解析容器名时固定使用，同 report_ws_api.cpp 约定）
constexpr std::string_view kNecessiContainerPrefix = "necessi_";

}  // namespace

std::string FormatWallTime(std::chrono::system_clock::time_point time_point) {
  const auto local_time = std::chrono::system_clock::to_time_t(time_point);
  std::tm tm_buf{};
  localtime_r(&local_time, &tm_buf);
  return absl::StrFormat("%04d-%02d-%02d %02d:%02d:%02d", tm_buf.tm_year + 1900,
                         tm_buf.tm_mon + 1, tm_buf.tm_mday, tm_buf.tm_hour,
                         tm_buf.tm_min, tm_buf.tm_sec);
}

std::string FormatWallTimeHM(std::chrono::system_clock::time_point time_point) {
  const auto local_time = std::chrono::system_clock::to_time_t(time_point);
  std::tm tm_buf{};
  localtime_r(&local_time, &tm_buf);
  return absl::StrFormat("%02d:%02d", tm_buf.tm_hour, tm_buf.tm_min);
}

std::string FormatElapsed(std::chrono::steady_clock::duration elapsed) {
  const auto total_seconds =
      std::chrono::duration_cast<std::chrono::seconds>(elapsed).count();
  if (total_seconds < 60) {
    return absl::StrFormat("%lld 秒", total_seconds);
  }
  if (total_seconds < 3600) {
    return absl::StrFormat("%lld 分 %02lld 秒", total_seconds / 60,
                           total_seconds % 60);
  }
  return absl::StrFormat("%lld 时 %02lld 分 %02lld 秒", total_seconds / 3600,
                         total_seconds % 3600 / 60, total_seconds % 60);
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

bool IsContainerAnomaly(int32_t status) {
  return status != kContainerStateRunning && status != kContainerStateHealthy;
}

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

}  // namespace greenseer
