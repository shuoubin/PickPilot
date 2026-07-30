#include "absl/log/log.h"
#include "server.hpp"
#include "site.pb.h"

namespace greenseer {

crow::status Server::ListSiteHandler(const AuthContext &auth,
                                     GetSiteResponse &res) {
  if (!mongodb_helper_->ListSites(res, SiteFilterFor(auth))) {
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  return crow::status::OK;
}

void Server::RegisterSiteAPI() {
  CROW_ROUTE((*app_), "/api/sites")
  ([this](const crow::request &req) {
    return AuthenticatedGetHandler<GetSiteResponse>(
        req, [this](const AuthContext &auth, GetSiteResponse &response) {
          return ListSiteHandler(auth, response);
        });
  });
}

}  // namespace greenseer
