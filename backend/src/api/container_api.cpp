#include "absl/log/log.h"
#include "server.hpp"

namespace greenseer {

crow::status Server::CreateContainerHandler(const CreateContainerRequest &req,
                                            CreateContainerResponse &res) {
  const auto connection =
      tunnel_registry_->GetByWorkstationId(req.workstation_id());
  if (!connection) {
    return crow::status::NOT_FOUND;
  }

  auto result = connection->CreateContainer(req);
  if (!result) {
    LOG(ERROR) << "创建容器失败: agent 无响应";
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  res = std::move(*result->mutable_response());
  return static_cast<crow::status>(result->code());
}

crow::status Server::StartContainerHandler(const StartContainerRequest &req,
                                           StartContainerResponse &res) {
  const auto connection =
      tunnel_registry_->GetByWorkstationId(req.workstation_id());
  if (!connection) {
    return crow::status::NOT_FOUND;
  }

  auto result = connection->StartContainer(req);
  if (!result) {
    LOG(ERROR) << "启动容器失败: agent 无响应";
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  res = std::move(*result->mutable_response());
  return static_cast<crow::status>(result->code());
}

crow::status Server::StopContainerHandler(const StopContainerRequest &req,
                                          StopContainerResponse &res) {
  const auto connection =
      tunnel_registry_->GetByWorkstationId(req.workstation_id());
  if (!connection) {
    return crow::status::NOT_FOUND;
  }

  auto result = connection->StopContainer(req);
  if (!result) {
    LOG(ERROR) << "停止容器失败: agent 无响应";
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  res = std::move(*result->mutable_response());
  return static_cast<crow::status>(result->code());
}

crow::status Server::RestartContainerHandler(const RestartContainerRequest &req,
                                             RestartContainerResponse &res) {
  const auto connection =
      tunnel_registry_->GetByWorkstationId(req.workstation_id());
  if (!connection) {
    return crow::status::NOT_FOUND;
  }

  auto result = connection->RestartContainer(req);
  if (!result) {
    LOG(ERROR) << "重启容器失败: agent 无响应";
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  res = std::move(*result->mutable_response());
  return static_cast<crow::status>(result->code());
}

crow::status Server::DeleteContainerHandler(const DeleteContainerRequest &req,
                                            DeleteContainerResponse &res) {
  const auto connection =
      tunnel_registry_->GetByWorkstationId(req.workstation_id());
  if (!connection) {
    return crow::status::NOT_FOUND;
  }

  auto result = connection->DeleteContainer(req);
  if (!result) {
    LOG(ERROR) << "删除容器失败: agent 无响应";
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  res = std::move(*result->mutable_response());
  return static_cast<crow::status>(result->code());
}

void Server::RegisterContainerAPI() {
  CROW_ROUTE((*app_), "/api/container")
      .methods("POST"_method)([this](const crow::request &req) {
        return PostHandler<CreateContainerRequest, CreateContainerResponse>(
            req, [this](const CreateContainerRequest &req,
                        CreateContainerResponse &res) {
              return CreateContainerHandler(req, res);
            });
      });

  CROW_ROUTE((*app_), "/api/container/start")
      .methods("POST"_method)([this](const crow::request &req) {
        return PostHandler<StartContainerRequest, StartContainerResponse>(
            req, [this](const StartContainerRequest &req,
                        StartContainerResponse &res) {
              return StartContainerHandler(req, res);
            });
      });

  CROW_ROUTE((*app_), "/api/container/stop")
      .methods("POST"_method)([this](const crow::request &req) {
        return PostHandler<StopContainerRequest, StopContainerResponse>(
            req, [this](const StopContainerRequest &req,
                        StopContainerResponse &res) {
              return StopContainerHandler(req, res);
            });
      });

  CROW_ROUTE((*app_), "/api/container/restart")
      .methods("POST"_method)([this](const crow::request &req) {
        return PostHandler<RestartContainerRequest, RestartContainerResponse>(
            req, [this](const RestartContainerRequest &req,
                        RestartContainerResponse &res) {
              return RestartContainerHandler(req, res);
            });
      });

  CROW_ROUTE((*app_), "/api/container/delete")
      .methods("POST"_method)([this](const crow::request &req) {
        return PostHandler<DeleteContainerRequest, DeleteContainerResponse>(
            req, [this](const DeleteContainerRequest &req,
                        DeleteContainerResponse &res) {
              return DeleteContainerHandler(req, res);
            });
      });
}
}  // namespace greenseer
