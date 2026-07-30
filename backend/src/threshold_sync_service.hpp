#pragma once

#include <cmath>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

#include "helper/mongodb_helper.hpp"
#include "worker_queue.hpp"

namespace greenseer {

class TunnelConnection;

class ThresholdSyncService {
 public:
  ThresholdSyncService(MongodbHelper *mongodb, BackgroundExecutor *executor);

  void OnConnectionRegistered(
      const std::string &host_ip,
      const std::shared_ptr<TunnelConnection> &connection);
  void RequestSync(const std::string &server_id,
                   const std::shared_ptr<TunnelConnection> &connection,
                   double threshold_percent);
  void Invalidate(const std::string &server_id);

 private:
  enum class SyncState { Pending, InFlight, Synced };

  struct Entry {
    SyncState state = SyncState::Pending;
    double target = 0.0;
    double synced = 0.0;
  };

  void EnqueueSync(const std::string &server_id,
                   const std::shared_ptr<TunnelConnection> &connection,
                   double threshold_percent);

  MongodbHelper *mongodb_;
  BackgroundExecutor *executor_;
  std::mutex mutex_;
  std::unordered_map<std::string, Entry> entries_;
};

}  // namespace greenseer
