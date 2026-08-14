#include "server_api.hpp"

#include "ascii_validation.hpp"

namespace greenseer {

ServerApi::ServerApi(crow::SimpleApp &app, ProtoJsonResponder &responder,
                     ServerDao &server_dao, SiteDao &site_dao)
    : app_(app),
      responder_(responder),
      server_dao_(server_dao),
      site_dao_(site_dao) {}

crow::status ServerApi::ListServerHandler(const AuthContext &auth,
                                          ListServersHttpResponse &res) {
  if (!server_dao_.List(res, SiteFilterFor(auth))) {
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  return crow::status::OK;
}

crow::status ServerApi::CreateServerHandler(const AuthContext & /*auth*/,
                                            const CreateServerHttpRequest &req,
                                            CreateServerHttpResponse &res) {
  if (req.ip().empty()) {
    res.set_message("创建服务器时必须提供有效的IP");
    return crow::status::BAD_REQUEST;
  }
  if (req.site_id().empty()) {
    res.set_message("创建服务器时必须选择场地");
    return crow::status::BAD_REQUEST;
  }
  if (ContainsNonAscii(req.name())) {
    res.set_message("服务器名称不能包含非ASCII字符");
    return crow::status::BAD_REQUEST;
  }

  std::string site_name;
  if (!site_dao_.GetName(req.site_id(), site_name)) {
    res.set_message("场地不存在");
    return crow::status::BAD_REQUEST;
  }

  if (!server_dao_.Create(req, site_name, res)) {
    return crow::status::BAD_REQUEST;
  }
  return crow::status::CREATED;
}

crow::status ServerApi::DeleteServerHandler(const AuthContext & /*auth*/,
                                            const DeleteServerHttpRequest &req,
                                            DeleteServerHttpResponse &res) {
  if (req.id().empty()) {
    res.set_message("服务器ID不能为空");
    return crow::status::BAD_REQUEST;
  }
  if (!server_dao_.Delete(req, res)) {
    return crow::status::BAD_REQUEST;
  }
  return crow::status::NO_CONTENT;
}

void ServerApi::Register() {
  CROW_ROUTE((app_), "/api/servers")
  ([this](const crow::request &req) {
    return AuthenticatedGetHandler<ListServersHttpResponse>(
        responder_, req,
        [this](const AuthContext &auth, ListServersHttpResponse &response) {
          return ListServerHandler(auth, response);
        });
  });

  CROW_ROUTE((app_), "/api/server")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedAdminPostHandler<CreateServerHttpRequest,
                                             CreateServerHttpResponse>(
            responder_, req,
            [this](const AuthContext &auth,
                   const CreateServerHttpRequest &request,
                   CreateServerHttpResponse &response) {
              return CreateServerHandler(auth, request, response);
            });
      });

  CROW_ROUTE((app_), "/api/server/delete")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedAdminPostHandler<DeleteServerHttpRequest,
                                             DeleteServerHttpResponse>(
            responder_, req,
            [this](const AuthContext &auth,
                   const DeleteServerHttpRequest &request,
                   DeleteServerHttpResponse &response) {
              return DeleteServerHandler(auth, request, response);
            });
      });
}

}  // namespace greenseer
