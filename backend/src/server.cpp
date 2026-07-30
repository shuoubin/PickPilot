#include "server.hpp"

#include "absl/log/log.h"

using google::protobuf::util::MessageToJsonString;

namespace greenseer {

constexpr int kConcurrency = 10;

Server::Server(const std::string &mongodb_uri, int port,
               std::unique_ptr<TunnelServerOptions> tunnel_options,
               int agent_offline_seconds)
    : background_executor_(2),
      mongodb_helper_(std::make_unique<MongodbHelper>(mongodb_uri)),
      tunnel_registry_(std::make_unique<TunnelRegistry>(mongodb_helper_.get(),
                                                        agent_offline_seconds)),
      tunnel_server_(std::make_unique<TunnelServer>(tunnel_registry_.get(),
                                                    std::move(tunnel_options))),
      threshold_sync_service_(std::make_unique<ThresholdSyncService>(
          mongodb_helper_.get(), &background_executor_)) {
  app_->port(port);

  json_print_options_.always_print_enums_as_ints = true;
  json_print_options_.preserve_proto_field_names = true;
  json_print_options_.always_print_fields_with_no_presence = true;

  tunnel_server_->SetOnConnected(
      [this](const std::string &host_ip,
             const std::shared_ptr<TunnelConnection> &connection) {
        threshold_sync_service_->OnConnectionRegistered(host_ip, connection);
      });
}

void Server::RegisterRouter() {
  RegisterUserAPI();
  RegisterServerAPI();
  RegisterSiteAPI();
  RegisterWorkstationAPI();
  RegisterContainerAPI();
  RegisterModelAPI();
}

void Server::Start() {
  if (running_.exchange(true)) {
    return;
  }

  BootstrapAdminIfNeeded();
  RegisterRouter();

  if (!tunnel_server_->Start()) {
    LOG(ERROR) << "Failed to start tunnel gRPC server";
    running_.store(false);
    return;
  }

  app_->concurrency(kConcurrency).run();
}

void Server::Stop() {
  if (!running_.exchange(false)) {
    return;
  }
  app_->stop();
  background_executor_.Stop();
  tunnel_server_->Stop();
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
