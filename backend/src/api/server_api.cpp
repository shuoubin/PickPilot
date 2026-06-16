#include <cmath>
#include <future>
#include <string>
#include <vector>

#include "absl/log/log.h"
#include "server.hpp"

namespace greenseer {

crow::status Server::ListServerHandler(GetServerResponse &res) {
  if (!mongodb_helper_->ListServers(res)) {
    return crow::status::BAD_REQUEST;
  }

  std::vector<std::future<ServerLiveStatus>> live_status_futures;
  live_status_futures.reserve(res.servers_size());
  for (const auto &server : res.servers()) {
    auto stub = agent_node_manager_->GetStubForServer(server.id(), server.ip(),
                                                      server.port());
    live_status_futures.push_back(std::async(
        std::launch::async,
        [this, server_id = server.id(), stub = std::move(stub)]() mutable {
          if (!stub) {
            return ServerLiveStatus{};
          }
          return agent_node_manager_->FetchServerLiveStateForServer(server_id,
                                                                    *stub);
        }));
  }

  for (int i = 0; i < res.servers_size(); ++i) {
    auto *server = res.mutable_servers(i);
    const std::string server_id = server->id();
    const double threshold = server->disk_threshold_percent();
    const auto live_status = live_status_futures[i].get();
    server->set_status(live_status.state);
    server->set_disk_total_bytes(live_status.disk_total_bytes);
    server->set_disk_used_bytes(live_status.disk_used_bytes);
    double usage_percent = 0.0;
    if (live_status.disk_total_bytes > 0) {
      usage_percent = static_cast<double>(live_status.disk_used_bytes) /
                      static_cast<double>(live_status.disk_total_bytes);
    }
    server->set_disk_usage_percent(usage_percent);
    server->set_disk_threshold_percent(threshold);
    if (live_status.cpu_usage_percent.has_value()) {
      server->set_cpu_usage_percent(*live_status.cpu_usage_percent);
    }
    if (live_status.memory_total_bytes.has_value()) {
      server->set_memory_total_bytes(*live_status.memory_total_bytes);
    }
    if (live_status.memory_used_bytes.has_value()) {
      server->set_memory_used_bytes(*live_status.memory_used_bytes);
    }

    bool should_sync_threshold = false;
    {
      const std::lock_guard threshold_lock(server_threshold_mutex_);
      if (live_status.state != ServerState::SERVER_STATE_ONLINE) {
        server_threshold_synced_.erase(server_id);
      } else {
        auto synced = server_threshold_synced_.find(server_id);
        if (synced == server_threshold_synced_.end() ||
            std::fabs(synced->second - threshold) > 1e-9) {
          should_sync_threshold = true;
        }
      }
    }

    if (should_sync_threshold) {
      UpdateDiskThresholdRequest threshold_request;
      threshold_request.set_server_id(server_id);
      threshold_request.set_disk_threshold_percent(threshold);

      UpdateDiskThresholdResult threshold_result;
      const bool update_ok = agent_node_manager_->UpdateDiskThresholdForServer(
          server_id, server->ip(), server->port(), threshold_request,
          &threshold_result);
      if (update_ok && threshold_result.code() == 0) {
        const std::lock_guard threshold_lock(server_threshold_mutex_);
        server_threshold_synced_[server_id] =
            threshold_result.effective_threshold_percent();
      } else if (update_ok) {
        LOG(WARNING) << "Agent-node rejected threshold update, server_id="
                     << server_id << ", code=" << threshold_result.code()
                     << ", message=" << threshold_result.message();
      } else {
        LOG(WARNING) << "Failed to sync threshold to agent-node, server_id="
                     << server_id;
      }
    }

    // VIP 由 Agent HealthCheck 上报；未上报时保留 DB 已有值，避免误清空。
    if (!live_status.vip.empty()) {
      const std::string stored_vip = server->vip();
      server->set_vip(live_status.vip);
      if (stored_vip != live_status.vip) {
        mongodb_helper_->UpdateServerVip(
            ServerVipUpdate{server->id(), live_status.vip});
      }
    }
  }
  return crow::status::OK;
}

crow::status Server::UpdateServerHandler(const UpdateServerRequest &req,
                                         UpdateServerResponse &res) {
  if (req.id().empty()) {
    res.set_message("字段 id 不能为空");
    return crow::status::BAD_REQUEST;
  }
  if (req.disk_threshold_percent() <= 0.0 ||
      req.disk_threshold_percent() > 1.0) {
    res.set_message("disk_threshold_percent 取值范围应为 (0, 1]");
    return crow::status::BAD_REQUEST;
  }

  if (!mongodb_helper_->UpdateServerDiskThreshold(
          req.id(), req.disk_threshold_percent())) {
    res.set_message("服务器不存在");
    return crow::status::NOT_FOUND;
  }
  ServerInfo server_info;
  if (!mongodb_helper_->GetServer(req.id(), server_info)) {
    res.set_message("服务器更新成功（未查询到节点信息，稍后自动重试阈值同步）");
    return crow::status::OK;
  }

  UpdateDiskThresholdRequest threshold_request;
  threshold_request.set_server_id(req.id());
  threshold_request.set_disk_threshold_percent(req.disk_threshold_percent());

  UpdateDiskThresholdResult threshold_result;
  const bool update_ok = agent_node_manager_->UpdateDiskThresholdForServer(
      req.id(), server_info.ip(), server_info.port(), threshold_request,
      &threshold_result);
  if (update_ok && threshold_result.code() == 0) {
    const std::lock_guard threshold_lock(server_threshold_mutex_);
    server_threshold_synced_[req.id()] =
        threshold_result.effective_threshold_percent();
    res.set_message("服务器更新成功");
    return crow::status::OK;
  }

  {
    const std::lock_guard threshold_lock(server_threshold_mutex_);
    server_threshold_synced_.erase(req.id());
  }
  if (update_ok) {
    res.set_message("服务器更新成功，但 agent-node 未接受阈值更新，将自动重试");
    LOG(WARNING) << "Agent-node rejected threshold update for server_id="
                 << req.id() << ", code=" << threshold_result.code()
                 << ", message=" << threshold_result.message();
  } else {
    res.set_message(
        "服务器更新成功，但 agent-node 当前不可达，将在恢复后自动重试");
    LOG(WARNING) << "Failed to sync threshold after update, server_id="
                 << req.id();
  }
  return crow::status::OK;
}

crow::status Server::CreateServerHandler(const CreateServerRequest &req,
                                         CreateServerResponse &res) {
  if (!mongodb_helper_->CreateServer(req, res)) {
    return crow::status::BAD_REQUEST;
  }
  return crow::status::CREATED;
}

crow::status Server::DeleteServerHandler(const DeleteServerRequest &req,
                                         DeleteServerResponse &res) {
  // VIP 模型下工位通过 vip/vport 直连 Agent，不再绑定 server_id；
  // 物理机由 keepalived 管理 VIP 漂移，删除 server 记录仅移除配置与 channel
  // 缓存。
  if (!mongodb_helper_->DeleteServer(req, res)) {
    return crow::status::BAD_REQUEST;
  }
  agent_node_manager_->EvictServerChannel(req.id());
  {
    const std::lock_guard threshold_lock(server_threshold_mutex_);
    server_threshold_synced_.erase(req.id());
  }
  return crow::status::NO_CONTENT;
}

void Server::RegisterServerAPI() {
  CROW_ROUTE((*app_), "/api/servers")
  ([this] {
    return GetHandler<GetServerResponse>(
        [this](GetServerResponse &res) { return ListServerHandler(res); });
  });

  CROW_ROUTE((*app_), "/api/server")
      .methods("POST"_method)([this](const crow::request &req) {
        return PostHandler<CreateServerRequest, CreateServerResponse>(
            req,
            [this](const CreateServerRequest &req, CreateServerResponse &res) {
              return CreateServerHandler(req, res);
            });
      });

  CROW_ROUTE((*app_), "/api/server/delete")
      .methods("POST"_method)([this](const crow::request &req) {
        return PostHandler<DeleteServerRequest, DeleteServerResponse>(
            req,
            [this](const DeleteServerRequest &req, DeleteServerResponse &res) {
              return DeleteServerHandler(req, res);
            });
      });

  CROW_ROUTE((*app_), "/api/server/update")
      .methods("POST"_method)([this](const crow::request &req) {
        return PostHandler<UpdateServerRequest, UpdateServerResponse>(
            req, [this](const UpdateServerRequest &request,
                        UpdateServerResponse &response) {
              return UpdateServerHandler(request, response);
            });
      });
}

}  // namespace greenseer
