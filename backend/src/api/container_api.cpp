#include "absl/log/log.h"
#include "server.hpp"

namespace greenseer {

crow::status Server::CreateContainerHandler(const AuthContext &auth,
                                            const CreateContainerRequest &req,
                                            CreateContainerResponse &res) {
  if (!EnsureWorkstationAccess(auth, req.workstation_id())) {
    return crow::status::FORBIDDEN;
  }

  const auto connection = tunnel_registry_->GetByVip(req.vip());
  if (!connection) {
    res.set_message("agent未连接");
    return crow::status::NOT_FOUND;
  }

  auto result = connection->CreateContainer(req);
  if (!result) {
    res.set_message("agent无响应");
    LOG(ERROR) << "Create container failed: agent not responding";
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  res = std::move(*result->mutable_response());
  return static_cast<crow::status>(result->code());
}

crow::status Server::StartContainerHandler(const AuthContext &auth,
                                           const StartContainerRequest &req,
                                           StartContainerResponse &res) {
  if (!EnsureWorkstationAccess(auth, req.workstation_id())) {
    return crow::status::FORBIDDEN;
  }

  const auto connection = tunnel_registry_->GetByVip(req.vip());
  if (!connection) {
    res.set_message("agent未连接");
    return crow::status::NOT_FOUND;
  }

  auto result = connection->StartContainer(req);
  if (!result) {
    res.set_message("agent无响应");
    LOG(ERROR) << "Start container failed: agent not responding";
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  res = std::move(*result->mutable_response());
  return static_cast<crow::status>(result->code());
}

crow::status Server::StopContainerHandler(const AuthContext &auth,
                                          const StopContainerRequest &req,
                                          StopContainerResponse &res) {
  if (!EnsureWorkstationAccess(auth, req.workstation_id())) {
    return crow::status::FORBIDDEN;
  }

  const auto connection = tunnel_registry_->GetByVip(req.vip());
  if (!connection) {
    res.set_message("agent未连接");
    return crow::status::NOT_FOUND;
  }

  auto result = connection->StopContainer(req);
  if (!result) {
    res.set_message("agent无响应");
    LOG(ERROR) << "Stop container failed: agent not responding";
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  res = std::move(*result->mutable_response());
  return static_cast<crow::status>(result->code());
}

crow::status Server::RestartContainerHandler(const AuthContext &auth,
                                             const RestartContainerRequest &req,
                                             RestartContainerResponse &res) {
  if (!EnsureWorkstationAccess(auth, req.workstation_id())) {
    return crow::status::FORBIDDEN;
  }

  const auto connection = tunnel_registry_->GetByVip(req.vip());
  if (!connection) {
    res.set_message("agent未连接");
    return crow::status::NOT_FOUND;
  }

  auto result = connection->RestartContainer(req);
  if (!result) {
    res.set_message("agent无响应");
    LOG(ERROR) << "Restart container failed: agent not responding";
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  res = std::move(*result->mutable_response());
  return static_cast<crow::status>(result->code());
}

crow::status Server::DeleteContainerHandler(const AuthContext &auth,
                                            const DeleteContainerRequest &req,
                                            DeleteContainerResponse &res) {
  if (!EnsureWorkstationAccess(auth, req.workstation_id())) {
    return crow::status::FORBIDDEN;
  }

  const auto connection = tunnel_registry_->GetByVip(req.vip());
  if (!connection) {
    res.set_message("agent未连接");
    return crow::status::NOT_FOUND;
  }

  auto result = connection->DeleteContainer(req);
  if (!result) {
    res.set_message("agent无响应");
    LOG(ERROR) << "Delete container failed: agent not responding";
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  res = std::move(*result->mutable_response());
  return static_cast<crow::status>(result->code());
}

void Server::RegisterContainerAPI() {
  CROW_ROUTE((*app_), "/api/container")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedPostHandler<CreateContainerRequest,
                                        CreateContainerResponse>(
            req, true,
            [this](const AuthContext &auth,
                   const CreateContainerRequest &request,
                   CreateContainerResponse &response) {
              return CreateContainerHandler(auth, request, response);
            });
      });

  CROW_ROUTE((*app_), "/api/container/start")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedPostHandler<StartContainerRequest,
                                        StartContainerResponse>(
            req, false,
            [this](const AuthContext &auth,
                   const StartContainerRequest &request,
                   StartContainerResponse &response) {
              return StartContainerHandler(auth, request, response);
            });
      });

  CROW_ROUTE((*app_), "/api/container/stop")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedPostHandler<StopContainerRequest,
                                        StopContainerResponse>(
            req, false,
            [this](const AuthContext &auth, const StopContainerRequest &request,
                   StopContainerResponse &response) {
              return StopContainerHandler(auth, request, response);
            });
      });

  CROW_ROUTE((*app_), "/api/container/restart")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedPostHandler<RestartContainerRequest,
                                        RestartContainerResponse>(
            req, false,
            [this](const AuthContext &auth,
                   const RestartContainerRequest &request,
                   RestartContainerResponse &response) {
              return RestartContainerHandler(auth, request, response);
            });
      });

  CROW_ROUTE((*app_), "/api/container/delete")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedPostHandler<DeleteContainerRequest,
                                        DeleteContainerResponse>(
            req, true,
            [this](const AuthContext &auth,
                   const DeleteContainerRequest &request,
                   DeleteContainerResponse &response) {
              return DeleteContainerHandler(auth, request, response);
            });
      });
}
}  // namespace greenseer
