#include "site_api.hpp"

#include <crow/app.h>
#include <crow/common.h>
#include <crow/http_request.h>

#include "auth/auth_context.hpp"
#include "auth/auth_helper.hpp"
#include "db/site_dao.hpp"
#include "http/proto_json.hpp"
#include "site_http.pb.h"

namespace greenseer {

SiteApi::SiteApi(crow::SimpleApp &app, ProtoJsonResponder &responder,
                 SiteDao &site_dao)
    : app_(app), responder_(responder), site_dao_(site_dao) {}

crow::status SiteApi::ListSiteHandler(const AuthContext &auth,
                                      ListSiteHttpResponse &res) {
  if (!site_dao_.List(res, SiteFilterFor(auth))) {
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  return crow::status::OK;
}

crow::status SiteApi::CreateSiteHandler(const AuthContext & /*auth*/,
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

crow::status SiteApi::UpdateSiteHandler(const AuthContext & /*auth*/,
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

crow::status SiteApi::DeleteSiteHandler(const AuthContext & /*auth*/,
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

void SiteApi::Register() {
  CROW_ROUTE((app_), "/api/sites")
  ([this](const crow::request &req) {
    return AuthenticatedGetHandler<ListSiteHttpResponse>(
        responder_, req,
        [this](const AuthContext &auth, ListSiteHttpResponse &response) {
          return ListSiteHandler(auth, response);
        });
  });

  CROW_ROUTE((app_), "/api/site")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedAdminPostHandler<CreateSiteHttpRequest,
                                             CreateSiteHttpResponse>(
            responder_, req,
            [this](const AuthContext &auth,
                   const CreateSiteHttpRequest &request,
                   CreateSiteHttpResponse &response) {
              return CreateSiteHandler(auth, request, response);
            });
      });

  CROW_ROUTE((app_), "/api/site/update")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedAdminPostHandler<UpdateSiteHttpRequest,
                                             UpdateSiteHttpResponse>(
            responder_, req,
            [this](const AuthContext &auth,
                   const UpdateSiteHttpRequest &request,
                   UpdateSiteHttpResponse &response) {
              return UpdateSiteHandler(auth, request, response);
            });
      });

  CROW_ROUTE((app_), "/api/site/delete")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedAdminPostHandler<DeleteSiteHttpRequest,
                                             DeleteSiteHttpResponse>(
            responder_, req,
            [this](const AuthContext &auth,
                   const DeleteSiteHttpRequest &request,
                   DeleteSiteHttpResponse &response) {
              return DeleteSiteHandler(auth, request, response);
            });
      });
}

}  // namespace greenseer
