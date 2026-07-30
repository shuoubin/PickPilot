#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>
#include <unordered_set>
#include <vector>

#include "absl/log/log.h"
#include "server.hpp"

namespace greenseer {

crow::status Server::ListServerHandler(const AuthContext &auth,
                                       GetServerResponse &res) {
  if (!mongodb_helper_->ListServers(res, SiteFilterFor(auth))) {
    return crow::status::BAD_REQUEST;
  }

  for (int i = 0; i < res.servers_size(); ++i) {
    auto *server = res.mutable_servers(i);
    const auto connection = tunnel_registry_->GetByIp(server->ip());
    if (!connection) {
      server->set_status(ServerState::SERVER_STATE_OFFLINE);
      continue;
    }

    const auto health_info = connection->CurrentHealthInfo();
    const auto resource_info = connection->CurrentResourceUsage();

    server->set_status(health_info.status());
    server->set_disk_total_bytes(resource_info.disk_total_bytes());
    server->set_disk_used_bytes(resource_info.disk_used_bytes());
    double usage_percent = 0.0;
    if (resource_info.disk_total_bytes() > 0) {
      usage_percent = static_cast<double>(resource_info.disk_used_bytes()) /
                      static_cast<double>(resource_info.disk_total_bytes());
    }
    server->set_disk_usage_percent(usage_percent);
    server->set_cpu_usage_percent(resource_info.cpu_usage_percent());
    server->set_memory_total_bytes(resource_info.memory_total_bytes());
    server->set_memory_used_bytes(resource_info.memory_used_bytes());

    for (const auto &active_vip : health_info.vips()) {
      server->add_vips(active_vip);
    }
    if (health_info.status() == ServerState::SERVER_STATE_SLEEPING) {
      server->set_status(ServerState::SERVER_STATE_SLEEPING);
    }
  }
  return crow::status::OK;
}

crow::status Server::UpdateServerHandler(const AuthContext & /*auth*/,
                                         const UpdateServerRequest &req,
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

  threshold_sync_service_->Invalidate(req.id());
  ServerInfo server_info;
  std::string error_message;
  if (auto connection =
          GetConnectionForServer(req.id(), server_info, error_message)) {
    threshold_sync_service_->RequestSync(req.id(), connection,
                                         req.disk_threshold_percent());
  }

  res.set_message("服务器更新成功");
  return crow::status::OK;
}

crow::status Server::CreateServerHandler(const AuthContext & /*auth*/,
                                         const CreateServerRequest &req,
                                         CreateServerResponse &res) {
  if (req.ip().empty()) {
    res.set_message("创建服务器时必须提供有效的ip");
    return crow::status::BAD_REQUEST;
  }
  if (req.site_id().empty()) {
    res.set_message("创建服务器时必须选择场地");
    return crow::status::BAD_REQUEST;
  }
  if (!mongodb_helper_->CreateServer(req, res)) {
    return crow::status::BAD_REQUEST;
  }
  return crow::status::CREATED;
}

crow::status Server::DeleteServerHandler(const AuthContext & /*auth*/,
                                         const DeleteServerRequest &req,
                                         DeleteServerResponse &res) {
  if (!mongodb_helper_->DeleteServer(req, res)) {
    return crow::status::BAD_REQUEST;
  }
  threshold_sync_service_->Invalidate(req.id());
  return crow::status::NO_CONTENT;
}

std::shared_ptr<TunnelConnection> Server::GetConnectionForServer(
    const std::string &server_id, ServerInfo &server_info,
    std::string &error_message) {
  if (!mongodb_helper_->GetServer(server_id, server_info)) {
    error_message = "服务器不存在";
    return nullptr;
  }
  if (server_info.ip().empty()) {
    error_message = "服务器 IP 未配置";
    return nullptr;
  }
  auto connection = tunnel_registry_->GetByIp(server_info.ip());
  if (!connection) {
    error_message = "agent-node 离线";
    return nullptr;
  }
  return connection;
}

std::shared_ptr<TunnelConnection> Server::ResolveAgentConnection(
    const std::string &server_id, ServerInfo &server_info,
    std::string &error_message, crow::status &error_status) {
  if (server_id.empty()) {
    error_message = "字段 id 不能为空";
    error_status = crow::status::BAD_REQUEST;
    return nullptr;
  }
  auto connection =
      GetConnectionForServer(server_id, server_info, error_message);
  if (!connection) {
    error_status = error_message == "服务器不存在"
                       ? crow::status::NOT_FOUND
                       : crow::status::SERVICE_UNAVAILABLE;
    return nullptr;
  }
  return connection;
}

bool Server::IsAgentResultAcceptable(int32_t code) {
  return code == 0 ||
         code == static_cast<int32_t>(crow::status::PARTIAL_CONTENT);
}

namespace {

// Rules mirrored in frontend/src/utils/vipValidation.ts
bool ValidateVipLastOctet(const std::string &virtual_ip, std::string &message) {
  const auto last_dot = virtual_ip.rfind('.');
  if (last_dot == std::string::npos || last_dot + 1 >= virtual_ip.size()) {
    message = "虚拟 IP 格式无效";
    return false;
  }
  const std::string last_octet_str = virtual_ip.substr(last_dot + 1);
  if (last_octet_str.empty() ||
      !std::all_of(last_octet_str.begin(), last_octet_str.end(),
                   [](unsigned char character) {
                     return std::isdigit(character) != 0;
                   })) {
    message = "虚拟 IP 格式无效";
    return false;
  }
  const int last_octet = std::stoi(last_octet_str);
  if (last_octet != 10 && last_octet != 11) {
    message = "虚拟 IP 末位仅允许 10 或 11";
    return false;
  }
  return true;
}

bool ValidateVipConfig(const VipConfig &config, std::string &message) {
  if (config.role() == VIP_ROLE_UNSPECIFIED) {
    return true;
  }
  if (config.virtual_ip().empty()) {
    message = "虚拟 IP 不能为空";
    return false;
  }
  if (!ValidateVipLastOctet(config.virtual_ip(), message)) {
    return false;
  }
  if (config.interface_name().empty()) {
    message = "网卡名称不能为空";
    return false;
  }
  if (config.virtual_router_id() == 0) {
    message = "virtual_router_id 不能为 0";
    return false;
  }
  if (config.priority() == 0) {
    message = "priority 不能为 0";
    return false;
  }
  if (config.auth_pass().empty()) {
    message = "VRRP 密码不能为空";
    return false;
  }
  if (config.router_id().empty()) {
    message = "router_id 不能为空";
    return false;
  }
  if (config.prefix_len() == 0) {
    message = "prefix_len 不能为 0";
    return false;
  }
  return true;
}

bool ValidateVipConfigs(
    const google::protobuf::RepeatedPtrField<VipConfig> &configs,
    std::string &message) {
  int master_count = 0;
  std::unordered_set<std::string> virtual_ips;
  std::unordered_set<uint32_t> router_ids;
  for (const auto &config : configs) {
    if (config.role() == VIP_ROLE_UNSPECIFIED) {
      continue;
    }
    if (!ValidateVipConfig(config, message)) {
      return false;
    }
    if (config.role() == VIP_ROLE_MASTER) {
      ++master_count;
    }
    if (!virtual_ips.insert(config.virtual_ip()).second) {
      message = "虚拟 IP 重复: " + config.virtual_ip();
      return false;
    }
    if (!router_ids.insert(config.virtual_router_id()).second) {
      message = "virtual_router_id 重复: " +
                std::to_string(config.virtual_router_id());
      return false;
    }
  }
  if (master_count > 1) {
    message = "每台服务器最多只能配置 1 个 Master VIP";
    return false;
  }
  return true;
}

}  // namespace

crow::status Server::SaveVipConfigToDatabase(
    const std::string &server_id,
    const google::protobuf::RepeatedPtrField<VipConfig> &configs,
    std::string &message) {
  if (server_id.empty()) {
    message = "字段 id 不能为空";
    return crow::status::BAD_REQUEST;
  }

  if (!ValidateVipConfigs(configs, message)) {
    return crow::status::BAD_REQUEST;
  }

  ServerInfo server_info;
  if (!mongodb_helper_->GetServer(server_id, server_info)) {
    message = "服务器不存在";
    return crow::status::NOT_FOUND;
  }

  for (const auto &config : configs) {
    if (config.role() != VIP_ROLE_MASTER) {
      continue;
    }
    ServerInfo existing_master;
    if (mongodb_helper_->FindMasterServerForVipInSite(
            server_info.site_id(), config.virtual_ip(), server_id,
            existing_master)) {
      message = "站点已有 " + config.virtual_ip() +
                " 的 Master 服务器: " + existing_master.name();
      return crow::status::CONFLICT;
    }
  }

  if (!mongodb_helper_->UpdateServerVipConfig(server_id, configs)) {
    message = "保存 VIP 配置失败";
    return crow::status::INTERNAL_SERVER_ERROR;
  }

  message = "VIP 配置已保存";
  return crow::status::OK;
}

crow::status Server::ApplyVipConfigToAgent(const std::string &server_id,
                                           std::string &message) {
  ServerInfo server_info;
  crow::status error_status{crow::status::INTERNAL_SERVER_ERROR};
  const auto connection =
      ResolveAgentConnection(server_id, server_info, message, error_status);
  if (!connection) {
    return error_status;
  }

  DeployVipConfigRequest agent_req;
  *agent_req.mutable_vip_configs() = server_info.vip_configs();
  DeployVipConfigResult result;
  if (auto agent_result =
          connection->DeployVipConfig(agent_req, std::chrono::seconds(60))) {
    result = *agent_result;
  } else {
    message = "下发 VIP 配置超时";
    return crow::status::BAD_GATEWAY;
  }

  if (!IsAgentResultAcceptable(result.code())) {
    message = result.message();
    return crow::status::INTERNAL_SERVER_ERROR;
  }

  message = result.message();
  return crow::status::OK;
}

crow::status Server::UpdateServerSettingsHandler(
    const AuthContext &auth, const UpdateServerSettingsRequest &req,
    UpdateServerSettingsResponse &res) {
  if (req.id().empty()) {
    res.set_message("字段 id 不能为空");
    return crow::status::BAD_REQUEST;
  }
  if (req.disk_threshold_percent() <= 0.0 ||
      req.disk_threshold_percent() > 1.0) {
    res.set_message("disk_threshold_percent 取值范围应为 (0, 1]");
    return crow::status::BAD_REQUEST;
  }

  UpdateServerRequest update_req;
  update_req.set_id(req.id());
  update_req.set_disk_threshold_percent(req.disk_threshold_percent());
  UpdateServerResponse update_res;
  const auto update_status = UpdateServerHandler(auth, update_req, update_res);
  if (update_status != crow::status::OK) {
    res.set_message(update_res.message());
    return update_status;
  }

  std::string message;
  const auto vip_status =
      SaveVipConfigToDatabase(req.id(), req.vip_configs(), message);
  if (vip_status != crow::status::OK) {
    res.set_message(message);
    return vip_status;
  }

  const auto apply_status = ApplyVipConfigToAgent(req.id(), message);
  if (apply_status != crow::status::OK) {
    res.set_message(message);
    return apply_status;
  }

  res.set_message(message);
  return crow::status::OK;
}

crow::status Server::ServerSleepHandler(const AuthContext & /*auth*/,
                                        const ServerSleepRequest &req,
                                        ServerSleepResponse &res) {
  ServerInfo server_info;
  std::string error_message;
  crow::status error_status{crow::status::INTERNAL_SERVER_ERROR};
  const auto connection = ResolveAgentConnection(req.id(), server_info,
                                                 error_message, error_status);
  if (!connection) {
    res.set_message(error_message);
    return error_status;
  }

  ServerSleepRequest agent_req;
  agent_req.set_id(req.id());
  ServerSleepResult result;
  if (auto agent_result =
          connection->ServerSleep(agent_req, std::chrono::seconds(120))) {
    result = *agent_result;
  } else {
    res.set_message("休眠操作超时");
    return crow::status::BAD_GATEWAY;
  }

  if (!IsAgentResultAcceptable(result.code())) {
    res.set_message(result.message());
    return crow::status::INTERNAL_SERVER_ERROR;
  }

  res.set_message(result.message());
  res.set_stopped_containers(result.stopped_containers());
  res.set_status(ServerState::SERVER_STATE_SLEEPING);
  return crow::status::OK;
}

crow::status Server::ServerWakeHandler(const AuthContext & /*auth*/,
                                       const ServerWakeRequest &req,
                                       ServerWakeResponse &res) {
  ServerInfo server_info;
  std::string error_message;
  crow::status error_status{crow::status::INTERNAL_SERVER_ERROR};
  const auto connection = ResolveAgentConnection(req.id(), server_info,
                                                 error_message, error_status);
  if (!connection) {
    res.set_message(error_message);
    return error_status;
  }

  ServerWakeRequest agent_req;
  agent_req.set_id(req.id());
  ServerWakeResult result;
  if (auto agent_result =
          connection->ServerWake(agent_req, std::chrono::seconds(120))) {
    result = *agent_result;
  } else {
    res.set_message("唤醒操作超时");
    return crow::status::BAD_GATEWAY;
  }

  if (!IsAgentResultAcceptable(result.code())) {
    res.set_message(result.message());
    return crow::status::INTERNAL_SERVER_ERROR;
  }

  res.set_message(result.message());
  res.set_started_containers(result.started_containers());
  for (const auto &vip : result.vips()) {
    res.add_vips(vip);
  }
  res.set_status(ServerState::SERVER_STATE_ONLINE);
  return crow::status::OK;
}

void Server::RegisterServerAPI() {
  CROW_ROUTE((*app_), "/api/servers")
  ([this](const crow::request &req) {
    return AuthenticatedGetHandler<GetServerResponse>(
        req, [this](const AuthContext &auth, GetServerResponse &res) {
          return ListServerHandler(auth, res);
        });
  });

  CROW_ROUTE((*app_), "/api/server")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedPostHandler<CreateServerRequest,
                                        CreateServerResponse>(
            req, true,
            [this](const AuthContext &auth, const CreateServerRequest &request,
                   CreateServerResponse &response) {
              return CreateServerHandler(auth, request, response);
            });
      });

  CROW_ROUTE((*app_), "/api/server/delete")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedPostHandler<DeleteServerRequest,
                                        DeleteServerResponse>(
            req, true,
            [this](const AuthContext &auth, const DeleteServerRequest &request,
                   DeleteServerResponse &response) {
              return DeleteServerHandler(auth, request, response);
            });
      });

  CROW_ROUTE((*app_), "/api/server/update")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedPostHandler<UpdateServerRequest,
                                        UpdateServerResponse>(
            req, true,
            [this](const AuthContext &auth, const UpdateServerRequest &request,
                   UpdateServerResponse &response) {
              return UpdateServerHandler(auth, request, response);
            });
      });

  CROW_ROUTE((*app_), "/api/server/settings")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedPostHandler<UpdateServerSettingsRequest,
                                        UpdateServerSettingsResponse>(
            req, true,
            [this](const AuthContext &auth,
                   const UpdateServerSettingsRequest &request,
                   UpdateServerSettingsResponse &response) {
              return UpdateServerSettingsHandler(auth, request, response);
            });
      });

  CROW_ROUTE((*app_), "/api/server/sleep")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedPostHandler<ServerSleepRequest,
                                        ServerSleepResponse>(
            req, true,
            [this](const AuthContext &auth, const ServerSleepRequest &request,
                   ServerSleepResponse &response) {
              return ServerSleepHandler(auth, request, response);
            });
      });

  CROW_ROUTE((*app_), "/api/server/wake")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedPostHandler<ServerWakeRequest, ServerWakeResponse>(
            req, true,
            [this](const AuthContext &auth, const ServerWakeRequest &request,
                   ServerWakeResponse &response) {
              return ServerWakeHandler(auth, request, response);
            });
      });
}

}  // namespace greenseer
