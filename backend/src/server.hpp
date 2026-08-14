#pragma once
#include "api/server_api.hpp"
#include "api/site_api.hpp"
#include "api/user_api.hpp"
#include "helper/proto_json.hpp"
#include "helper/server_dao.hpp"
#include "helper/site_dao.hpp"
#include "helper/user_dao.hpp"

namespace greenseer {

class Server {
 public:
  Server(const std::string &mongodb_uri, int port);
  virtual ~Server();
  void Start();
  void Stop();

 private:
  void BootstrapAdminIfNeeded();

  std::atomic<bool> running_{false};
  std::unique_ptr<crow::SimpleApp> app_ = std::make_unique<crow::SimpleApp>();
  mongocxx::pool db_pool_;
  SiteDao site_dao_;
  UserDao user_dao_;
  ServerDao server_dao_;
  ProtoJsonResponder responder_;
  UserApi user_api_;
  SiteApi site_api_;
  ServerApi server_api_;
};

}  // namespace greenseer
