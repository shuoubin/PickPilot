#include "absl/log/log.h"
#include "server.hpp"
#include "site.pb.h"

namespace greenseer {

crow::status Server::ListSiteHandler(GetSiteResponse &res) {
  if (!mongodb_helper_->ListSites(res)) {
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  return crow::status::OK;
}

void Server::RegisterSiteAPI() {
  CROW_ROUTE((*app_), "/api/sites")
  ([this] {
    return GetHandler<GetSiteResponse>(
        [this](GetSiteResponse &res) { return ListSiteHandler(res); });
  });
}

}  // namespace greenseer
