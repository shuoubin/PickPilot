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

std::shared_ptr<Agent::Stub> Server::GetAgentStubForWorkstation(
    const std::string &workstation_id) {
  WorkstationInfo workstation;
  if (!mongodb_helper_->GetWorkstation(workstation_id, workstation)) {
    return nullptr;
  }
  if (workstation.server_id().empty()) {
    LOG(WARNING) << "工作站缺少 server_id: " << workstation_id;
    return nullptr;
  }
  ServerInfo srv;
  if (!mongodb_helper_->GetServer(workstation.server_id(), srv)) {
    return nullptr;
  }
  return agent_node_manager_->GetStubForServer(srv.id(), srv.ip(), srv.port());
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

  RegisterRouter();

  app_->concurrency(k_concurrency).run();
}

void Server::Stop() {
  if (!running_.exchange(false)) {
    return;
  }
  app_->stop();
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
