#pragma once

#include <string>
#include <vector>

#include "agent.pb.h"

namespace greenseer {

inline std::vector<std::string> CollectHealthVips(
    const HealthCheckRequest &health) {
  std::vector<std::string> vips;
  for (const auto &vip : health.vips()) {
    if (!vip.empty()) {
      vips.push_back(vip);
    }
  }
  return vips;
}

}  // namespace greenseer
