#include "tunnel_registry.hpp"

#include <cmath>

#include "absl/log/log.h"

namespace greenseer {

TunnelRegistry::TunnelRegistry(int agent_offline_seconds)
    : offline_threshold_(std::chrono::seconds(agent_offline_seconds)) {}

bool TunnelRegistry::UpdateConnection(
    const std::string &host_ip, const std::vector<std::string> &vips,
    std::shared_ptr<TunnelConnection> connection) {
  // 检查 IP 是否已存在且仍然存活
  std::shared_ptr<TunnelConnection> existing_conn;
  {
    const std::lock_guard lock(lock_);
    const auto existing = ip_to_connection_.find(host_ip);
    if (existing != ip_to_connection_.end()) {
      existing_conn = existing->second.lock();
    }
  }
  bool update_ip = false;
  if (existing_conn && existing_conn->IsAlive(offline_threshold_)) {
    LOG(WARNING) << "tunnel connection for ip = " << host_ip << " is alive";
  } else {
    // 更新IP连接映射
    const std::lock_guard lock(lock_);
    ip_to_connection_[host_ip] = connection;
    update_ip = true;
    LOG(INFO) << "Updated tunnel connection for ip = " << host_ip;
  }
  {
    // 更新VIP的连接映射
    const std::lock_guard lock(lock_);
    for (const auto &vip : vips) {
      if (!vip.empty()) {
        vip_to_connection_[vip] = connection;
        LOG(INFO) << "Updated tunnel connection for vip = " << vip << " by "
                  << host_ip;
      }
    }
  }
  return update_ip;
}

void TunnelRegistry::Unregister(std::shared_ptr<TunnelConnection> connection) {
  const std::lock_guard lock(lock_);
  for (auto it = ip_to_connection_.begin(); it != ip_to_connection_.end();) {
    const auto conn = it->second.lock();
    if (!conn) {
      it = ip_to_connection_.erase(it);
      continue;
    }
    if (conn.get() == connection.get() || !conn->IsAlive(offline_threshold_)) {
      LOG(INFO) << "Unregistered tunnel connection for ip = " << it->first;
      it = ip_to_connection_.erase(it);
    } else {
      ++it;
    }
  }
  for (auto it = vip_to_connection_.begin(); it != vip_to_connection_.end();) {
    const auto conn = it->second.lock();
    if (!conn) {
      it = vip_to_connection_.erase(it);
      continue;
    }
    if (conn.get() == connection.get() || !conn->IsAlive(offline_threshold_)) {
      LOG(INFO) << "Unregistered tunnel connection for vip = " << it->first;
      it = vip_to_connection_.erase(it);
    } else {
      ++it;
    }
  }
}

std::shared_ptr<TunnelConnection> TunnelRegistry::GetConnectionBase(
    const std::string &ip_key, ConnectionMap &ip_to_connection) {
  if (ip_key.empty()) {
    return nullptr;
  }
  std::shared_ptr<TunnelConnection> conn;
  {
    const std::lock_guard lock(lock_);
    const auto iter = ip_to_connection.find(ip_key);
    if (iter == ip_to_connection.end()) {
      return nullptr;
    }
    conn = iter->second.lock();
  }
  if (conn && conn->IsAlive(offline_threshold_)) {
    return conn;
  }
  return nullptr;
}

std::shared_ptr<TunnelConnection> TunnelRegistry::GetByIp(
    const std::string &host_ip) {
  return GetConnectionBase(host_ip, ip_to_connection_);
}

std::shared_ptr<TunnelConnection> TunnelRegistry::GetByVip(
    const std::string &vip) {
  return GetConnectionBase(vip, vip_to_connection_);
}

}  // namespace greenseer
