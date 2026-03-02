#include <cmath>

#include "server.hpp"

namespace greenseer {

crow::status Server::ListServerHandler(GetServerResponse &res) {
  if (!mongodb_helper_->ListServers(res)) {
    return crow::status::BAD_REQUEST;
  }
  for (auto &server : *res.mutable_servers()) {
    server.set_status(agent_node_manager_->GetAgentNodeStatus(server.id()));

    // 填充磁盘信息
    auto disk_info = agent_node_manager_->GetServerDiskInfo(server.id());
    server.set_disk_total_bytes(disk_info.total_bytes);
    server.set_disk_used_bytes(disk_info.used_bytes);
    server.set_disk_usage_percent(disk_info.usage_percent);
    server.set_disk_threshold_percent(disk_info.threshold_percent);
  }
  return crow::status::OK;
}

crow::status Server::UpdateServerHandler(const UpdateServerRequest &req,
                                         UpdateServerResponse &res) {
  agent_node_manager_->SetServerThreshold(req.id(),
                                          req.disk_threshold_percent());
  res.set_message("服务器更新成功");
  return crow::status::OK;
}

crow::status Server::CreateServerHandler(const CreateServerRequest &req,
                                         CreateServerResponse &res) {
  if (!mongodb_helper_->CreateServer(req, res)) {
    return crow::status::BAD_REQUEST;
  }
  agent_node_manager_->AddAgentNode(res.id(), req.ip(), req.port());
  return crow::status::CREATED;
}

crow::status Server::DeleteServerHandler(const DeleteServerRequest &req,
                                         DeleteServerResponse &res) {
  if (mongodb_helper_->CountWorkstationsByServerId(req.id()) > 0) {
    res.set_message("服务器下有工位，不允许删除");
    return crow::status::CONFLICT;
  }
  if (!mongodb_helper_->DeleteServer(req, res)) {
    return crow::status::BAD_REQUEST;
  }
  agent_node_manager_->RemoveAgentNode(req.id());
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
}

}  // namespace greenseer