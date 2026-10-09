#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "absl/strings/str_format.h"
#include "absl/strings/str_split.h"

namespace greenseer::net::mqtt {

// MQTT 主题格式是 agent/backend/frontend 三方的线上契约，禁止单边修改。
// 主题中的 target 段有两种语义：
//   - <server_id>：主机级命令（list/pull_necessi_version、update_agent、
//     update_vip_config、server_sleep、server_wake）与创建工位命令
//     （create_workstation，按指定服务器下发），由对应 server 的
//     agent 订阅执行；
//   - <workstation_id>：工位/容器命令（delete_workstation、container
//     create/start/stop/restart/remove、update_necessi），由当前托管该工位
//     （keepalived 实际持有其 VIP）的 agent 订阅执行。
inline std::string ServerRequestTopic(std::string_view site_id,
                                      std::string_view target) {
  return absl::StrFormat("/greenseer/v1/%s/server/%s/request", site_id, target);
}

inline std::string ServerResponseTopic(std::string_view site_id,
                                       std::string_view target) {
  return absl::StrFormat("/greenseer/v1/%s/server/%s/response", site_id,
                         target);
}

inline std::string ServerReportTopic(std::string_view site_id,
                                     std::string_view server_id,
                                     std::string_view kind) {
  return absl::StrFormat("/greenseer/v1/%s/server/%s/report/%s", site_id,
                         server_id, kind);
}

inline constexpr std::string_view kServerResponseTopicFilter =
    "/greenseer/v1/+/server/+/response";

// 报告主题过滤器：agent 发布 QoS 0 + retain，订阅侧匹配 QoS 0；
// admin 全量订阅（后端/前端），站点用户订阅
// /greenseer/v1/<site_id>/server/+/report/+
inline constexpr std::string_view kServerReportTopicFilter =
    "/greenseer/v1/+/server/+/report/+";

// 从请求主题 /greenseer/v1/<site_id>/server/<target>/request 中解析 target
// 段（server_id 或 workstation_id）；格式不符返回 nullopt。
inline std::optional<std::string> ServerRequestTopicTarget(
    std::string_view topic) {
  constexpr std::string_view kPrefix = "/greenseer/v1/";
  constexpr std::string_view kSuffix = "/server/";
  constexpr std::string_view kEnd = "/request";
  if (topic.size() < kEnd.size() ||
      topic.substr(topic.size() - kEnd.size()) != kEnd ||
      topic.substr(0, kPrefix.size()) != kPrefix) {
    return std::nullopt;
  }
  std::vector<std::string_view> parts = absl::StrSplit(
      topic.substr(kPrefix.size(), topic.size() - kPrefix.size() - kEnd.size()),
      '/');
  if (parts.size() != 3 || parts[1] != "server" || parts[0].empty() ||
      parts[2].empty()) {
    return std::nullopt;
  }
  return std::string(parts[2]);
}

// 判断主题是否为报告主题
//   /greenseer/v1/<site_id>/server/<server_id>/report/<kind>
// 与 kServerReportTopicFilter 同属主题契约，禁止单边修改。
inline bool IsServerReportTopic(std::string_view topic) {
  constexpr std::string_view kPrefix = "/greenseer/v1/";
  if (topic.size() <= kPrefix.size() ||
      topic.substr(0, kPrefix.size()) != kPrefix) {
    return false;
  }
  // 去掉前缀后为 <site_id>/server/<server_id>/report/<kind>，共 5 段
  std::vector<std::string_view> parts =
      absl::StrSplit(topic.substr(kPrefix.size()), '/');
  return parts.size() == 5 && parts[1] == "server" && parts[3] == "report" &&
         !parts[0].empty() && !parts[2].empty() && !parts[4].empty();
}

// 从报告主题中提取 <site_id> 段（WS 推送按场地过滤用）；
// 非报告主题/段数不符返回 nullopt。与 IsServerReportTopic 同属主题契约。
inline std::optional<std::string_view> ServerReportTopicSite(
    std::string_view topic) {
  constexpr std::string_view kPrefix = "/greenseer/v1/";
  if (topic.size() <= kPrefix.size() ||
      topic.substr(0, kPrefix.size()) != kPrefix) {
    return std::nullopt;
  }
  std::vector<std::string_view> parts =
      absl::StrSplit(topic.substr(kPrefix.size()), '/');
  if (parts.size() != 5 || parts[1] != "server" || parts[3] != "report") {
    return std::nullopt;
  }
  return parts[0];
}

// 从报告主题中提取 <server_id> 段（后端解析工位容器视图用）；
// 非报告主题/段数不符返回 nullopt。返回 std::string（复制），
// 避免持有临时 substr 的 string_view。
inline std::optional<std::string> ServerReportTopicServerId(
    std::string_view topic) {
  constexpr std::string_view kPrefix = "/greenseer/v1/";
  if (topic.size() <= kPrefix.size() ||
      topic.substr(0, kPrefix.size()) != kPrefix) {
    return std::nullopt;
  }
  std::vector<std::string_view> parts =
      absl::StrSplit(topic.substr(kPrefix.size()), '/');
  if (parts.size() != 5 || parts[1] != "server" || parts[3] != "report") {
    return std::nullopt;
  }
  return std::string(parts[2]);
}

}  // namespace greenseer::net::mqtt
