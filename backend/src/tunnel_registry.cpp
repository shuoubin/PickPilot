#include "tunnel_registry.hpp"

#include <cmath>

#include "absl/log/log.h"

namespace greenseer {

TunnelRegistry::TunnelRegistry(MongodbHelper *mongodb,
                               int agent_offline_seconds)
    : mongodb_(mongodb),
      offline_threshold_(std::chrono::seconds(agent_offline_seconds)) {}

bool TunnelRegistry::RejectIfAlive(
    const std::string &key,
    const std::unordered_map<std::string, std::weak_ptr<TunnelConnection>>
        &index,
    const char *label) {
  std::shared_ptr<TunnelConnection> existing_conn;
  {
    const std::lock_guard lock(lock_);
    const auto existing = index.find(key);
    if (existing != index.end()) {
      existing_conn = existing->second.lock();
    }
  }
  if (existing_conn) {
    if (existing_conn->IsAlive(offline_threshold_)) {
      LOG(WARNING) << "tunnel connection for " << label << "=" << key
                   << " is alive";
      return true;
    }
    LOG(INFO) << "Replacing stale tunnel connection for " << label << "="
              << key;
  }
  return false;
}

bool TunnelRegistry::Register(const std::string &host_ip,
                              const std::vector<std::string> &vips,
                              std::shared_ptr<TunnelConnection> connection) {
  if (RejectIfAlive(host_ip, ip_to_connection_, "ip")) {
    return false;
  }
  for (const auto &vip : vips) {
    if (!vip.empty() && RejectIfAlive(vip, vip_to_connection_, "vip")) {
      return false;
    }
  }
  const std::lock_guard lock(lock_);
  ip_to_connection_[host_ip] = connection;
  for (const auto &vip : vips) {
    if (!vip.empty()) {
      vip_to_connection_[vip] = connection;
    }
  }
  return true;
}

void TunnelRegistry::Unregister(std::shared_ptr<TunnelConnection> connection) {
  const std::lock_guard lock(lock_);
  for (auto it = ip_to_connection_.begin(); it != ip_to_connection_.end();) {
    const auto conn = it->second.lock();
    if (conn) {
      if (conn.get() == connection.get()) {
        it = ip_to_connection_.erase(it);
      } else {
        ++it;
      }
    } else {
      it = ip_to_connection_.erase(it);
    }
  }
  for (auto it = vip_to_connection_.begin(); it != vip_to_connection_.end();) {
    const auto conn = it->second.lock();
    if (conn) {
      if (conn.get() == connection.get()) {
        it = vip_to_connection_.erase(it);
      } else {
        ++it;
      }
    } else {
      it = vip_to_connection_.erase(it);
    }
  }
  for (auto it = workstation_id_to_connection_.begin();
       it != workstation_id_to_connection_.end();) {
    if (auto locked = it->second.lock()) {
      if (locked.get() == connection.get()) {
        it = workstation_id_to_connection_.erase(it);
      } else {
        ++it;
      }
    } else {
      it = workstation_id_to_connection_.erase(it);
    }
  }
}

void TunnelRegistry::SyncVips(const std::vector<std::string> &old_vips,
                              const std::vector<std::string> &new_vips,
                              std::shared_ptr<TunnelConnection> connection) {
  const std::unordered_set<std::string> old_set(old_vips.begin(),
                                                old_vips.end());
  std::unordered_set<std::string> new_set(new_vips.begin(), new_vips.end());
  if (old_set == new_set) {
    return;
  }
  const std::lock_guard lock(lock_);
  for (const auto &vip : old_set) {
    if (!vip.empty() && new_set.find(vip) == new_set.end()) {
      vip_to_connection_.erase(vip);
    }
  }
  for (const auto &vip : new_set) {
    if (!vip.empty()) {
      vip_to_connection_[vip] = connection;
    }
  }
}

void TunnelRegistry::UpdateIp(const std::string &old_ip,
                              const std::string &new_ip,
                              std::shared_ptr<TunnelConnection> connection) {
  if (old_ip == new_ip) {
    return;
  }
  const std::lock_guard lock(lock_);
  if (!old_ip.empty()) {
    ip_to_connection_.erase(old_ip);
  }
  ip_to_connection_[new_ip] = connection;
}

std::shared_ptr<TunnelConnection> TunnelRegistry::ResolveConnection(
    const std::shared_ptr<TunnelConnection> &connection) const {
  if (connection && connection->IsAlive(offline_threshold_)) {
    return connection;
  }
  return nullptr;
}

std::shared_ptr<TunnelConnection> TunnelRegistry::GetByIp(
    const std::string &host_ip) {
  if (host_ip.empty()) {
    return nullptr;
  }
  std::shared_ptr<TunnelConnection> conn;
  {
    const std::lock_guard lock(lock_);
    const auto iter = ip_to_connection_.find(host_ip);
    if (iter == ip_to_connection_.end()) {
      return nullptr;
    }
    conn = iter->second.lock();
  }
  return ResolveConnection(conn);
}

std::shared_ptr<TunnelConnection> TunnelRegistry::GetByVip(
    const std::string &vip) {
  if (vip.empty()) {
    return nullptr;
  }
  std::shared_ptr<TunnelConnection> conn;
  {
    const std::lock_guard lock(lock_);
    const auto iter = vip_to_connection_.find(vip);
    if (iter == vip_to_connection_.end()) {
      return nullptr;
    }
    conn = iter->second.lock();
  }
  return ResolveConnection(conn);
}

std::shared_ptr<TunnelConnection> TunnelRegistry::GetByWorkstationId(
    const std::string &workstation_id) {
  {
    std::shared_ptr<TunnelConnection> cached;
    {
      const std::lock_guard lock(lock_);
      const auto iter = workstation_id_to_connection_.find(workstation_id);
      if (iter != workstation_id_to_connection_.end()) {
        cached = iter->second.lock();
      }
    }
    if (cached) {
      if (auto conn = ResolveConnection(cached)) {
        return conn;
      }
      const std::lock_guard lock(lock_);
      workstation_id_to_connection_.erase(workstation_id);
    }
  }

  WorkstationInfo workstation;
  if (!mongodb_->GetWorkstation(workstation_id, workstation)) {
    return nullptr;
  }
  if (workstation.vip().empty()) {
    LOG(WARNING) << "工位缺少vip: " << workstation_id;
    return nullptr;
  }

  auto conn = GetByVip(workstation.vip());
  if (conn) {
    const std::lock_guard lock(lock_);
    workstation_id_to_connection_[workstation_id] = conn;
  }
  return conn;
}

void TunnelRegistry::RemoveWorkstationCache(const std::string &workstation_id) {
  const std::lock_guard lock(lock_);
  workstation_id_to_connection_.erase(workstation_id);
}

}  // namespace greenseer
