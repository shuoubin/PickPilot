#pragma once

#include <chrono>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>

#include "helper/mongodb_helper.hpp"
#include "server.pb.h"
#include "tunnel_connection.hpp"

namespace greenseer {

class TunnelRegistry {
 public:
  explicit TunnelRegistry(MongodbHelper* mongodb, int agent_offline_seconds);

  bool Register(const std::string& vip,
                std::shared_ptr<TunnelConnection> connection);
  void Unregister(std::shared_ptr<TunnelConnection> connection);
  void UpdateVip(const std::string& old_vip, const std::string& new_vip,
                 std::shared_ptr<TunnelConnection> connection);

  std::shared_ptr<TunnelConnection> GetByVip(const std::string& vip);
  std::shared_ptr<TunnelConnection> GetByWorkstationId(
      const std::string& workstation_id);

  void RemoveWorkstationCache(const std::string& workstation_id);

  std::chrono::seconds OfflineThreshold() const { return offline_threshold_; }

 private:
  std::shared_ptr<TunnelConnection> ResolveConnection(
      const std::shared_ptr<TunnelConnection>& connection) const;

  MongodbHelper* mongodb_;
  std::chrono::seconds offline_threshold_;
  std::unordered_map<std::string, std::weak_ptr<TunnelConnection>>
      vip_to_connection_;
  std::unordered_map<std::string, std::weak_ptr<TunnelConnection>>
      workstation_id_to_connection_;
  std::mutex lock_;
};

}  // namespace greenseer
