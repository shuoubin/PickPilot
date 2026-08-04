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
  explicit TunnelRegistry(int agent_offline_seconds);

  bool UpdateConnection(const std::string &host_ip,
                        const std::vector<std::string> &vips,
                        std::shared_ptr<TunnelConnection> connection);
  void Unregister(std::shared_ptr<TunnelConnection> connection);

  std::shared_ptr<TunnelConnection> GetByIp(const std::string &host_ip);
  std::shared_ptr<TunnelConnection> GetByVip(const std::string &vip);

  std::chrono::seconds OfflineThreshold() const { return offline_threshold_; }

 private:
  using ConnectionMap =
      std::unordered_map<std::string, std::weak_ptr<TunnelConnection>>;
  std::shared_ptr<TunnelConnection> ResolveConnection(
      const std::shared_ptr<TunnelConnection> &connection) const;
  std::shared_ptr<TunnelConnection> GetConnectionBase(
      const std::string &ip_key, ConnectionMap &ip_to_connection);

  std::mutex lock_;
  ConnectionMap ip_to_connection_;
  ConnectionMap vip_to_connection_;
  std::chrono::seconds offline_threshold_;
};

}  // namespace greenseer
