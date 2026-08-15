#pragma once

#include <chrono>
#include <string>
#include <string_view>

#include "absl/strings/str_format.h"

namespace greenseer::net::mqtt {

inline constexpr auto kReconnectInitialDelay = std::chrono::milliseconds(3000);
inline constexpr auto kReconnectMaxDelay = std::chrono::seconds(1200);

inline std::string BrokerUri(std::string_view host, int port) {
  return absl::StrFormat("tcp://%s:%d", host, port);
}

}  // namespace greenseer::net::mqtt
