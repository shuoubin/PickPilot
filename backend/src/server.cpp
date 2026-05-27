#include "server.hpp"

#include "absl/log/log.h"

using google::protobuf::util::MessageToJsonString;

namespace greenseer {

constexpr int kConcurrency = 10;

Server::Server(const std::string &mongodb_uri, int port)
    : mongodb_helper_(std::make_unique<MongodbHelper>(mongodb_uri)) {
  app_->port(port);

  json_print_options_.always_print_enums_as_ints = true;
  json_print_options_.preserve_proto_field_names = true;
  json_print_options_.always_print_fields_with_no_presence = true;
}

std::shared_ptr<Agent::Stub> Server::GetAgentStubForWorkstation(
    const std::string &workstation_id) {
  WorkstationInfo workstation;
  if (!mongodb_helper_->GetWorkstation(workstation_id, workstation)) {
    return nullptr;
  }
  if (workstation.vip().empty() || workstation.vport() <= 0) {
    LOG(WARNING) << "工作站缺少 vip/vport: " << workstation_id;
    return nullptr;
  }
  agent_node_manager_->AddWorkstation(
      workstation_id,
      WorkstationEndpoint{workstation.vip(), workstation.vport()});
  return agent_node_manager_->GetAgentNodeByWorkstationId(workstation_id);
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

  app_->concurrency(kConcurrency).run();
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
  if (status_code == crow::NO_CONTENT || status_code == crow::NOT_MODIFIED) {
    return crow::response(status_code);
  }
  crow::response response(status_code);
  if (!MessageToJsonString(message, &response.body, json_print_options_).ok()) {
    return crow::response(crow::status::INTERNAL_SERVER_ERROR);
  }
  response.set_header("Content-Type", "application/json");
  return response;
}

}  // namespace greenseer
