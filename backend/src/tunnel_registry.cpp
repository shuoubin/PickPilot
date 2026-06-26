#include "tunnel_registry.hpp"

#include <cmath>

#include "absl/log/log.h"

namespace greenseer {

TunnelRegistry::TunnelRegistry(MongodbHelper* mongodb,
                               int agent_offline_seconds)
    : mongodb_(mongodb),
      offline_threshold_(std::chrono::seconds(agent_offline_seconds)) {}

bool TunnelRegistry::Register(const std::string& vip,
                              std::shared_ptr<TunnelConnection> connection) {
  std::shared_ptr<TunnelConnection> existing_conn;
  {
    const std::lock_guard lock(lock_);
    const auto existing = vip_to_connection_.find(vip);
    if (existing != vip_to_connection_.end()) {
      existing_conn = existing->second.lock();
    }
  }
  if (existing_conn) {
    if (existing_conn->IsAlive(offline_threshold_)) {
      LOG(WARNING) << "tunnel connection for vip=" << vip << " is alive";
      return false;
    }
    existing_conn->Shutdown();
  }
  const std::lock_guard lock(lock_);
  vip_to_connection_[vip] = connection;
  return true;
}

void TunnelRegistry::Unregister(std::shared_ptr<TunnelConnection> connection) {
  const std::lock_guard lock(lock_);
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

void TunnelRegistry::UpdateVip(const std::string& old_vip,
                               const std::string& new_vip,
                               std::shared_ptr<TunnelConnection> connection) {
  if (old_vip == new_vip) {
    return;
  }
  const std::lock_guard lock(lock_);
  if (!old_vip.empty()) {
    vip_to_connection_.erase(old_vip);
  }
  vip_to_connection_[new_vip] = connection;
}

std::shared_ptr<TunnelConnection> TunnelRegistry::ResolveConnection(
    const std::shared_ptr<TunnelConnection>& connection) const {
  if (connection && connection->IsAlive(offline_threshold_)) {
    return connection;
  }
  return nullptr;
}

std::shared_ptr<TunnelConnection> TunnelRegistry::GetByVip(
    const std::string& vip) {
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
    const std::string& workstation_id) {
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

void TunnelRegistry::RemoveWorkstationCache(const std::string& workstation_id) {
  const std::lock_guard lock(lock_);
  workstation_id_to_connection_.erase(workstation_id);
}

}  // namespace greenseer
