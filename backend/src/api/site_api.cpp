#include "server.hpp"

namespace greenseer {

crow::status Server::ListSiteHandler(const AuthContext &auth,
                                     GetSiteHttpResponse &res) {
  if (!site_dao_.List(res, SiteFilterFor(auth))) {
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  return crow::status::OK;
}

crow::status Server::CreateSiteHandler(const AuthContext & /*auth*/,
                                       const CreateSiteHttpRequest &req,
                                       CreateSiteHttpResponse &res) {
  if (req.site_name().empty()) {
    res.set_message("场地名称不能为空");
    return crow::status::BAD_REQUEST;
  }
  if (!site_dao_.Create(req, res)) {
    return crow::status::BAD_REQUEST;
  }
  return crow::status::CREATED;
}

crow::status Server::UpdateSiteHandler(const AuthContext & /*auth*/,
                                       const UpdateSiteHttpRequest &req,
                                       UpdateSiteHttpResponse &res) {
  if (req.id().empty()) {
    res.set_message("场地ID不能为空");
    return crow::status::BAD_REQUEST;
  }
  if (req.has_site_name() && req.site_name().empty()) {
    res.set_message("场地名称不能为空");
    return crow::status::BAD_REQUEST;
  }
  if (!site_dao_.Update(req, res)) {
    return crow::status::BAD_REQUEST;
  }
  return crow::status::OK;
}

crow::status Server::DeleteSiteHandler(const AuthContext & /*auth*/,
                                       const DeleteSiteHttpRequest &req,
                                       DeleteSiteHttpResponse &res) {
  if (req.id().empty()) {
    res.set_message("场地ID不能为空");
    return crow::status::BAD_REQUEST;
  }
  if (!site_dao_.Delete(req, res)) {
    return crow::status::BAD_REQUEST;
  }
  return crow::status::OK;
}

void Server::RegisterSiteAPI() {
  CROW_ROUTE((*app_), "/api/sites")
  ([this](const crow::request &req) {
    return AuthenticatedGetHandler<GetSiteHttpResponse>(
        req, [this](const AuthContext &auth, GetSiteHttpResponse &response) {
          return ListSiteHandler(auth, response);
        });
  });

  CROW_ROUTE((*app_), "/api/site")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedAdminPostHandler<CreateSiteHttpRequest,
                                             CreateSiteHttpResponse>(
            req, [this](const AuthContext &auth,
                        const CreateSiteHttpRequest &request,
                        CreateSiteHttpResponse &response) {
              return CreateSiteHandler(auth, request, response);
            });
      });

  CROW_ROUTE((*app_), "/api/site/update")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedAdminPostHandler<UpdateSiteHttpRequest,
                                             UpdateSiteHttpResponse>(
            req, [this](const AuthContext &auth,
                        const UpdateSiteHttpRequest &request,
                        UpdateSiteHttpResponse &response) {
              return UpdateSiteHandler(auth, request, response);
            });
      });

  CROW_ROUTE((*app_), "/api/site/delete")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedAdminPostHandler<DeleteSiteHttpRequest,
                                             DeleteSiteHttpResponse>(
            req, [this](const AuthContext &auth,
                        const DeleteSiteHttpRequest &request,
                        DeleteSiteHttpResponse &response) {
              return DeleteSiteHandler(auth, request, response);
            });
      });
}

}  // namespace greenseer
