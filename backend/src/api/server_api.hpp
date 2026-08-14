#pragma once

#include "helper/auth_context.hpp"
#include "helper/proto_json.hpp"
#include "helper/server_dao.hpp"
#include "helper/site_dao.hpp"

namespace greenseer {

// /api/server* 路由注册
class ServerApi {
 public:
  ServerApi(crow::SimpleApp &app, ProtoJsonResponder &responder,
            ServerDao &server_dao, SiteDao &site_dao);

  void Register();

 private:
  crow::status ListServerHandler(const AuthContext &auth,
                                 ListServersHttpResponse &res);
  crow::status CreateServerHandler(const AuthContext &auth,
                                   const CreateServerHttpRequest &req,
                                   CreateServerHttpResponse &res);
  crow::status DeleteServerHandler(const AuthContext &auth,
                                   const DeleteServerHttpRequest &req,
                                   DeleteServerHttpResponse &res);

  crow::SimpleApp &app_;
  ProtoJsonResponder &responder_;
  ServerDao &server_dao_;
  SiteDao &site_dao_;
};

}  // namespace greenseer
