#include "server.hpp"

#include "absl/log/log.h"

using google::protobuf::util::MessageToJsonString;

namespace greenseer {

constexpr int k_concurrency = 10;

Server::Server(const std::string &mongodb_uri, int port)
    : mongodb_helper_(std::make_unique<MongodbHelper>(mongodb_uri)) {
  app_->port(port);

  // 设置JSON打印选项
  json_print_options_.always_print_enums_as_ints = true;  // 枚举作为数字输出
  json_print_options_.preserve_proto_field_names = true;  // 保持原始字段名
  json_print_options_.always_print_fields_with_no_presence =
      true;  // 保留空字段
}

/**
 * @brief 初始化代理节点
 * 从MongoDB中获取服务器列表，并添加代理节点
 * 从MongoDB中获取工作站列表，并添加工作站
 */
void Server::InitAgentNodes() {
  GetServerResponse servers_response;
  if (mongodb_helper_->ListServers(servers_response)) {
    for (const auto &server : servers_response.servers()) {
      agent_node_manager_->AddAgentNode(server.id(), server.ip(),
                                        server.port());
    }
  }

  // 注册 UpdateServerHandler
  CROW_ROUTE((*app_), "/api/server/update")
      .methods(crow::HTTPMethod::POST)([&](const crow::request &req) {
        UpdateServerRequest request;
        UpdateServerResponse response;

        auto json = crow::json::load(req.body);
        if (!json) {
          return crow::response(crow::status::BAD_REQUEST);
        }

        if (json.has("id")) {
          request.set_id(json["id"].s());
        }
        if (json.has("disk_threshold_percent")) {
          request.set_disk_threshold_percent(
              json["disk_threshold_percent"].d());
        }

        auto status = UpdateServerHandler(request, response);
        return ResponseMessage(response, status);
      });

  GetWorkstationResponse workstations_response;
  if (mongodb_helper_->ListWorkstations(workstations_response)) {
    for (const auto &workstation : workstations_response.workstations()) {
      agent_node_manager_->AddWorkstation(workstation.id(),
                                          workstation.server_id());
    }
  }
}

void Server::RegisterRouter() {
  RegisterServerAPI();
  RegisterWorkstationAPI();
  RegisterContainerAPI();
  RegisterModelAPI();
}

void Server::Start() {
  if (running_.exchange(true)) {
    return;
  }

  InitAgentNodes();
  agent_node_manager_->Start();

  RegisterRouter();

  app_->concurrency(k_concurrency).run();
}

void Server::Stop() {
  if (!running_.exchange(false)) {
    return;
  }
  app_->stop();
  agent_node_manager_->Stop();
}

Server::~Server() { Stop(); }

crow::response Server::ResponseMessage(const google::protobuf::Message &message,
                                       int status_code) {
  // 如果状态码为NO_CONTENT或NOT_MODIFIED，则返回空响应
  if (status_code == crow::NO_CONTENT || status_code == crow::NOT_MODIFIED) {
    return crow::response(status_code);
  }
  // 否则，将消息转换为JSON，并返回响应
  crow::response response(status_code);
  if (!MessageToJsonString(message, &response.body, json_print_options_).ok()) {
    return crow::response(crow::status::INTERNAL_SERVER_ERROR);
  }
  response.set_header("Content-Type", "application/json");
  return response;
}

}  // namespace greenseer