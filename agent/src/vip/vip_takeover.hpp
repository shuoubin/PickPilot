#pragma once

#include <string>
#include <unordered_set>
#include <vector>

#include "agent_config.hpp"
#include "db/workstation_dao.hpp"

namespace greenseer {

// VIP 接管：status_timer 每周期对账活跃 VIP 与上次已知集合，对新出现的 VIP
// 按工位 last_version 部署 necessi 容器（无 last_version 则跳过；
// develop 版 TunnelClient::QueryHealthInfo
// 同语义的 MQTT 移植）。仅 status_timer 线程调用，无需加锁。
class VipTakeover {
 public:
  VipTakeover(AgentConfig config, mongocxx::pool &db_pool);

  // 对账并接管；返回 true 表示本周期部署了至少一个工位容器（供调用方 Wake
  // containers_status_timer）。host_sleeping 为 true 时整周期跳过。不抛异常。
  bool Check(const std::vector<std::string> &active_vips, bool host_sleeping);

 private:
  AgentConfig config_;
  WorkstationDao workstation_dao_;
  std::unordered_set<std::string> last_known_vips_;
};

}  // namespace greenseer
