#pragma once

#include "helper/auth_context.hpp"
#include "helper/proto_json.hpp"
#include "helper/site_dao.hpp"

namespace greenseer {

// /api/site* 路由注册
class SiteApi {
 public:
  SiteApi(crow::SimpleApp &app, ProtoJsonResponder &responder,
          SiteDao &site_dao);

  void Register();

 private:
  crow::status ListSiteHandler(const AuthContext &auth,
                               ListSiteHttpResponse &res);
  crow::status CreateSiteHandler(const AuthContext &auth,
                                 const CreateSiteHttpRequest &req,
                                 CreateSiteHttpResponse &res);
  crow::status UpdateSiteHandler(const AuthContext &auth,
                                 const UpdateSiteHttpRequest &req,
                                 UpdateSiteHttpResponse &res);
  crow::status DeleteSiteHandler(const AuthContext &auth,
                                 const DeleteSiteHttpRequest &req,
                                 DeleteSiteHttpResponse &res);

  crow::SimpleApp &app_;
  ProtoJsonResponder &responder_;
  SiteDao &site_dao_;
};

}  // namespace greenseer
