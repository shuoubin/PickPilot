#include "server.hpp"

using google::protobuf::util::MessageToJsonString;

namespace greenseer {

constexpr int kConcurrency = 10;

Server::Server(const std::string &mongodb_uri, int port)
    : db_pool_(mongocxx::uri(mongodb_uri)),
      site_dao_(db_pool_),
      user_dao_(db_pool_, site_dao_) {
  app_->port(port);

  json_print_options_.always_print_enums_as_ints = true;
  json_print_options_.preserve_proto_field_names = true;
  json_print_options_.always_print_fields_with_no_presence = true;
}

void Server::RegisterRouter() {
  RegisterUserAPI();
  RegisterSiteAPI();
}

void Server::Start() {
  if (running_.exchange(true)) {
    return;
  }

  BootstrapAdminIfNeeded();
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
