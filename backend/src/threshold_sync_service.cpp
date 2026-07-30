#include "threshold_sync_service.hpp"

#include <utility>

#include "absl/log/log.h"
#include "tunnel_connection.hpp"

namespace greenseer {

ThresholdSyncService::ThresholdSyncService(MongodbHelper *mongodb,
                                           BackgroundExecutor *executor)
    : mongodb_(mongodb), executor_(executor) {}

void ThresholdSyncService::OnConnectionRegistered(
    const std::string &host_ip,
    const std::shared_ptr<TunnelConnection> &connection) {
  ServerInfo server_info;
  if (!mongodb_->FindServerByIp(host_ip, server_info)) {
    return;
  }
  RequestSync(server_info.id(), connection,
              server_info.disk_threshold_percent());
}

void ThresholdSyncService::RequestSync(
    const std::string &server_id,
    const std::shared_ptr<TunnelConnection> &connection,
    double threshold_percent) {
  if (!connection) {
    return;
  }

  bool should_enqueue = false;
  {
    const std::lock_guard lock(mutex_);
    auto &entry = entries_[server_id];
    entry.target = threshold_percent;
    if (entry.state == SyncState::InFlight) {
      return;
    }
    if (entry.state == SyncState::Synced &&
        std::fabs(entry.synced - threshold_percent) <= 1e-9) {
      return;
    }
    entry.state = SyncState::Pending;
    should_enqueue = true;
  }

  if (should_enqueue) {
    EnqueueSync(server_id, connection, threshold_percent);
  }
}

void ThresholdSyncService::Invalidate(const std::string &server_id) {
  const std::lock_guard lock(mutex_);
  entries_.erase(server_id);
}

void ThresholdSyncService::EnqueueSync(
    const std::string &server_id,
    const std::shared_ptr<TunnelConnection> &connection,
    double threshold_percent) {
  {
    const std::lock_guard lock(mutex_);
    auto iter = entries_.find(server_id);
    if (iter == entries_.end() || iter->second.state != SyncState::Pending) {
      return;
    }
    iter->second.state = SyncState::InFlight;
  }

  const std::weak_ptr<TunnelConnection> weak_connection = connection;
  const bool enqueued = executor_->Enqueue(
      [this, weak_connection, server_id, threshold_percent]() {
        const auto mark_state = [&](SyncState next_state, double synced_value) {
          const std::lock_guard lock(mutex_);
          auto iter = entries_.find(server_id);
          if (iter == entries_.end()) {
            return;
          }
          iter->second.state = next_state;
          if (next_state == SyncState::Synced) {
            iter->second.synced = synced_value;
          }
        };

        const auto connection = weak_connection.lock();
        if (!connection) {
          mark_state(SyncState::Pending, 0.0);
          return;
        }

        UpdateDiskThresholdRequest threshold_request;
        threshold_request.set_server_id(server_id);
        threshold_request.set_disk_threshold_percent(threshold_percent);

        UpdateDiskThresholdResult threshold_result;
        bool update_ok = false;
        if (auto result = connection->UpdateDiskThreshold(threshold_request)) {
          threshold_result = *result;
          update_ok = true;
        }

        if (update_ok && threshold_result.code() == 0) {
          mark_state(SyncState::Synced,
                     threshold_result.effective_threshold_percent());
        } else {
          mark_state(SyncState::Pending, 0.0);
          if (update_ok) {
            LOG(WARNING) << "Agent-node rejected threshold update, server_id="
                         << server_id << ", code=" << threshold_result.code()
                         << ", message=" << threshold_result.message();
          } else {
            LOG(WARNING) << "Failed to sync threshold to agent-node, server_id="
                         << server_id;
          }
        }
      });

  if (!enqueued) {
    const std::lock_guard lock(mutex_);
    auto iter = entries_.find(server_id);
    if (iter != entries_.end()) {
      iter->second.state = SyncState::Pending;
    }
  }
}

}  // namespace greenseer
