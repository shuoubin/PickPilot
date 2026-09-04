#include "vip_takeover.hpp"

#include <absl/log/log.h>

#include <exception>
#include <string>
#include <unordered_set>
#include <vector>

#include "agent_config.hpp"
#include "docker/container_util.hpp"
#include "mongocxx/pool-fwd.hpp"
#include "necessi_container_name.hpp"

namespace greenseer {

VipTakeover::VipTakeover(const AgentConfig &config, mongocxx::pool &db_pool)
    : site_id_(config.site_id),
      necessi_container_prefix_(config.necessi_container_prefix),
      workstation_dao_(db_pool) {}

bool VipTakeover::Check(const std::vector<std::string> &active_vips,
                        bool host_sleeping) {
  // 宿主睡眠时整周期跳过，last_known_vips_ 保持不变：唤醒后状态目录已被清空，
  // 重新持有 VIP 时仍会触发接管（与 HandleServerWake 的启动为幂等重复）
  if (host_sleeping) {
    return false;
  }

  try {
    const auto containers = ListNecessiContainers(necessi_container_prefix_);
    if (!containers.has_value()) {
      // 枚举失败跳过本 tick 且不更新 last_known：下周期重试，避免
      // 瞬态 docker 故障烧掉一次性触发
      LOG(WARNING) << "VIP takeover: failed to list Docker containers, "
                      "skipping tick";
      return false;
    }

    bool started_any = false;
    for (const auto &vip : active_vips) {
      if (last_known_vips_.count(vip) != 0) {
        continue;
      }

      std::vector<std::string> workstation_names;
      if (!workstation_dao_.ListWorkstationsByVip(vip, site_id_,
                                                  workstation_names)) {
        LOG(ERROR) << "VIP takeover: failed to resolve workstations for "
                   << vip;
        continue;  // 不标记 known：下周期重试
      }

      for (const auto &workstation_name : workstation_names) {
        for (const auto &container : *containers) {
          if (IsNecessiContainerForWorkstation(container.name,
                                               necessi_container_prefix_,
                                               workstation_name) &&
              IsStoppedLike(container.status)) {
            if (StartContainerByName(container.name)) {
              LOG(INFO) << "VIP takeover: started " << container.name << " for "
                        << vip;
              started_any = true;
            } else {
              LOG(ERROR) << "VIP takeover: failed to start " << container.name
                         << " for " << vip;
            }
          }
        }
      }
      last_known_vips_.insert(vip);
    }

    // 剪枝：VIP 消失后再出现会重新触发接管
    const std::unordered_set<std::string> active_set(active_vips.begin(),
                                                     active_vips.end());
    for (auto it = last_known_vips_.begin(); it != last_known_vips_.end();) {
      if (active_set.count(*it) == 0) {
        it = last_known_vips_.erase(it);
      } else {
        ++it;
      }
    }
    return started_any;
  } catch (const std::exception &e) {
    // TimerThread 回调不允许抛异常（逃逸会 std::terminate），兜底捕获
    LOG(ERROR) << "VIP takeover check failed: " << e.what();
    return false;
  }
}

}  // namespace greenseer
