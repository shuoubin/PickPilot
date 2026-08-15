#pragma once

#include <cstdint>

namespace greenseer::net::mqtt {

// MQTT 命令执行结果码契约（ServerMqttResponse 各 payload 的 status_code）。
// 现状：0 = 成功；206 (HTTP PARTIAL_CONTENT) = 部分成功；其余为失败。
inline constexpr int32_t kCommandOk = 0;
inline constexpr int32_t kCommandPartialSuccess = 206;
inline constexpr int32_t kCommandFailed = 500;

inline constexpr bool IsCommandResultAcceptable(int32_t code) {
  return code == kCommandOk || code == kCommandPartialSuccess;
}

}  // namespace greenseer::net::mqtt
