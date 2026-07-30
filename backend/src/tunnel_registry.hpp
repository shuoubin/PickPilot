#pragma once

#include <chrono>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "helper/mongodb_helper.hpp"
#include "server.pb.h"
#include "tunnel_connection.hpp"

namespace greenseer {

class TunnelRegistry {
 public:
  explicit TunnelRegistry(MongodbHelper *mongodb, int agent_offline_seconds);

  bool Register(const std::string &host_ip,
                const std::vector<std::string> &vips,
                std::shared_ptr<TunnelConnection> connection);
  void Unregister(std::shared_ptr<TunnelConnection> connection);
  void SyncVips(const std::vector<std::string> &old_vips,
                const std::vector<std::string> &new_vips,
                std::shared_ptr<TunnelConnection> connection);
  void UpdateIp(const std::string &old_ip, const std::string &new_ip,
                std::shared_ptr<TunnelConnection> connection);

  std::shared_ptr<TunnelConnection> GetByIp(const std::string &host_ip);
  std::shared_ptr<TunnelConnection> GetByVip(const std::string &vip);
  std::shared_ptr<TunnelConnection> GetByWorkstationId(
      const std::string &workstation_id);

  void RemoveWorkstationCache(const std::string &workstation_id);

  std::chrono::seconds OfflineThreshold() const { return offline_threshold_; }

 private:
  std::shared_ptr<TunnelConnection> ResolveConnection(
      const std::shared_ptr<TunnelConnection> &connection) const;
  bool RejectIfAlive(
      const std::string &key,
      const std::unordered_map<std::string, std::weak_ptr<TunnelConnection>>
          &index,
      const char *label);

  MongodbHelper *mongodb_;
  std::chrono::seconds offline_threshold_;
  std::unordered_map<std::string, std::weak_ptr<TunnelConnection>>
      ip_to_connection_;
  std::unordered_map<std::string, std::weak_ptr<TunnelConnection>>
      vip_to_connection_;
  std::unordered_map<std::string, std::weak_ptr<TunnelConnection>>
      workstation_id_to_connection_;
  std::mutex lock_;
};

}  // namespace greenseer
