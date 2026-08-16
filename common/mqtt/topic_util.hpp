#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "absl/strings/str_format.h"
#include "absl/strings/str_split.h"

namespace greenseer::net::mqtt {

// MQTT 主题格式是 agent/backend/frontend 三方的线上契约，禁止单边修改。
// 主题中的 target 段有两种语义：
//   - <server_id>：主机级命令（list/pull_necessi_version、update_vip_config、
//     server_sleep、server_wake），由对应 server 的 agent 订阅执行；
//   - <vip>：工位/容器命令（create/delete_workstation、container
//     create/start/stop/restart/remove），由 keepalived 实际持有该 VIP
//     （MASTER）的 agent 订阅执行。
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

// 从请求主题 /greenseer/v1/<site_id>/server/<target>/request 中解析 target
// 段（server_id 或 vip）；格式不符返回 nullopt。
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

}  // namespace greenseer::net::mqtt
