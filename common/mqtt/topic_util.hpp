#pragma once

#include <string>
#include <string_view>

#include "absl/strings/str_format.h"

namespace greenseer::net::mqtt {

// MQTT 主题格式是 agent/backend/frontend 三方的线上契约，禁止单边修改。
inline std::string ServerRequestTopic(std::string_view site_id,
                                      std::string_view server_id) {
  return absl::StrFormat("/greenseer/v1/%s/server/%s/request", site_id,
                         server_id);
}

inline std::string ServerResponseTopic(std::string_view site_id,
                                       std::string_view server_id) {
  return absl::StrFormat("/greenseer/v1/%s/server/%s/response", site_id,
                         server_id);
}

inline std::string ServerReportTopic(std::string_view site_id,
                                     std::string_view server_id,
                                     std::string_view kind) {
  return absl::StrFormat("/greenseer/v1/%s/server/%s/report/%s", site_id,
                         server_id, kind);
}

inline constexpr std::string_view kServerResponseTopicFilter =
    "/greenseer/v1/+/server/+/response";

}  // namespace greenseer::net::mqtt
