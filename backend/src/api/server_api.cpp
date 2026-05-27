#include <cmath>
#include <future>
#include <vector>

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
    const double threshold = server->disk_threshold_percent();
    const auto live_status = live_status_futures[i].get();
    server->set_status(live_status.state);
    server->set_disk_total_bytes(live_status.disk_total_bytes);
    server->set_disk_used_bytes(live_status.disk_used_bytes);
    if (live_status.disk_total_bytes > 0) {
      server->set_disk_usage_percent(
          static_cast<double>(live_status.disk_used_bytes) /
          static_cast<double>(live_status.disk_total_bytes));
    } else {
      server->set_disk_usage_percent(0.0);
    }
    server->set_disk_threshold_percent(threshold);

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
  if (!mongodb_helper_->UpdateServerDiskThreshold(
          req.id(), req.disk_threshold_percent())) {
    res.set_message("服务器不存在");
    return crow::status::NOT_FOUND;
  }
  res.set_message("服务器更新成功");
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
      .methods(crow::HTTPMethod::POST)([this](const crow::request &req) {
        UpdateServerRequest request;
        UpdateServerResponse response;

        auto json = crow::json::load(req.body);
        if (!json) {
          return crow::response(crow::status::BAD_REQUEST);
        }

        if (json.has("id")) {
          request.set_id(json["id"].s());
        }
        if (request.id().empty()) {
          return crow::response(crow::status::BAD_REQUEST);
        }
        if (json.has("disk_threshold_percent")) {
          request.set_disk_threshold_percent(
              json["disk_threshold_percent"].d());
        }

        auto status = UpdateServerHandler(request, response);
        return ResponseMessage(response, status);
      });
}

}  // namespace greenseer
