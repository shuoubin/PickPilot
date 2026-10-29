#include "vip_takeover.hpp"

#include <absl/log/log.h>

#include <exception>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include "agent_config.hpp"
#include "mongocxx/pool-fwd.hpp"
#include "necessi/necessi_deploy.hpp"

namespace greenseer {

VipTakeover::VipTakeover(AgentConfig config, mongocxx::pool &db_pool)
    : config_(std::move(config)), workstation_dao_(db_pool) {}

bool VipTakeover::Check(const std::vector<std::string> &active_vips,
                        bool host_sleeping) {
  // 宿主睡眠时整周期跳过，last_known_vips_ 保持不变：唤醒后状态目录已被清空，
  // 重新持有 VIP 时仍会触发接管（与 HandleServerWake 的启动为幂等重复）
  if (host_sleeping) {
    return false;
  }

  try {
    bool deployed_any = false;
    for (const auto &vip : active_vips) {
      if (last_known_vips_.count(vip) != 0) {
        continue;
      }

      std::vector<std::string> workstation_ids;
      if (!workstation_dao_.ListWorkstationIdsByVip(vip, config_.site_id,
                                                    workstation_ids)) {
        LOG(ERROR) << "VIP takeover: failed to resolve workstations for "
                   << vip;
        continue;  // 不标记 known：下周期重试
      }

      for (const auto &workstation_id : workstation_ids) {
        std::string deploy_version;
        if (!workstation_dao_.GetLastVersion(workstation_id, deploy_version)) {
          LOG(ERROR) << "VIP takeover: failed to read last_version for "
                     << workstation_id << " (vip " << vip << ")";
          continue;
        }
        if (deploy_version.empty()) {
          LOG(INFO) << "VIP takeover: skip deploy for workstation "
                    << workstation_id << " (no last_version, vip " << vip
                    << ")";
          continue;
        }
        const auto outcome =
            DeployWorkstationNecessi(config_, workstation_dao_, workstation_id,
                                     deploy_version, config_.server_type);
        switch (outcome.status) {
          case NecessiDeployOutcome::Status::kOk:
            LOG(INFO) << "VIP takeover: deployed necessi for workstation "
                      << workstation_id << " (vip " << vip << ")";
            deployed_any = true;
            break;
          case NecessiDeployOutcome::Status::kAlreadyRunning:
            LOG(INFO) << "VIP takeover: workstation " << workstation_id
                      << " already running (vip " << vip << ")";
            deployed_any = true;
            break;
          case NecessiDeployOutcome::Status::kFailed:
            LOG(ERROR) << "VIP takeover: deploy failed for workstation "
                       << workstation_id << " (vip " << vip
                       << "): " << outcome.message;
            break;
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
    return deployed_any;
  } catch (const std::exception &e) {
    // TimerThread 回调不允许抛异常（逃逸会 std::terminate），兜底捕获
    LOG(ERROR) << "VIP takeover check failed: " << e.what();
    return false;
  }
}

}  // namespace greenseer
