#include "absl/log/log.h"
#include "server.hpp"

namespace greenseer {

namespace {

bool SyncWorkstationContainerStatus(MongodbHelper *mongodb,
                                    const std::string &workstation_id,
                                    const WorkstationContainerInfo &container) {
  if (mongodb->UpsertWorkstationContainer(workstation_id, container)) {
    return true;
  }
  LOG(ERROR) << "同步工位容器状态到 MongoDB 失败: " << workstation_id;
  return false;
}

}  // namespace

crow::status Server::CreateContainerHandler(const CreateContainerRequest &req,
                                            CreateContainerResponse &res) {
  if (mongodb_helper_->CountContainersByWorkstationId(req.workstation_id()) >
      0) {
    res.set_message("工位已有容器，请先删除后再创建");
    return crow::status::CONFLICT;
  }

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

  if (result->code() != crow::status::CREATED) {
    return static_cast<crow::status>(result->code());
  }

  if (!mongodb_helper_->CreateContainer(req, res)) {
    LOG(ERROR) << "MongoDB保存容器失败,回滚删除已创建的容器: " << res.id();
    DeleteContainerRequest rollback_req;
    rollback_req.set_id(res.id());
    rollback_req.set_workstation_id(req.workstation_id());
    connection->DeleteContainer(rollback_req);
    return crow::status::INTERNAL_SERVER_ERROR;
  }

  return crow::status::CREATED;
}

crow::status Server::StartContainerHandler(const StartContainerRequest &req,
                                           StartContainerResponse &res) {
  WorkstationInfo workstation;
  if (!mongodb_helper_->GetWorkstation(req.workstation_id(), workstation)) {
    return crow::status::NOT_FOUND;
  }
  if (!workstation.has_container()) {
    return crow::status::NOT_FOUND;
  }

  const auto connection =
      tunnel_registry_->GetByWorkstationId(req.workstation_id());
  if (!connection) {
    return crow::status::NOT_FOUND;
  }

  StartContainerRequest real_req = req;
  real_req.set_id(workstation.container().name());
  auto result = connection->StartContainer(real_req);
  if (!result) {
    LOG(ERROR) << "启动容器失败: agent 无响应";
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  res = std::move(*result->mutable_response());

  if (result->code() == crow::status::NO_CONTENT ||
      result->code() == crow::status::NOT_MODIFIED) {
    if (workstation.container().status() != CONTAINER_STATE_RUNNING) {
      auto updated = workstation.container();
      updated.set_status(CONTAINER_STATE_RUNNING);
      SyncWorkstationContainerStatus(mongodb_helper_.get(),
                                     req.workstation_id(), updated);
    }
  }
  return static_cast<crow::status>(result->code());
}

crow::status Server::StopContainerHandler(const StopContainerRequest &req,
                                          StopContainerResponse &res) {
  WorkstationInfo workstation;
  if (!mongodb_helper_->GetWorkstation(req.workstation_id(), workstation)) {
    return crow::status::NOT_FOUND;
  }
  if (!workstation.has_container()) {
    return crow::status::NOT_FOUND;
  }

  const auto connection =
      tunnel_registry_->GetByWorkstationId(req.workstation_id());
  if (!connection) {
    return crow::status::NOT_FOUND;
  }

  StopContainerRequest real_req = req;
  real_req.set_id(workstation.container().name());
  auto result = connection->StopContainer(real_req);
  if (!result) {
    LOG(ERROR) << "停止容器失败: agent 无响应";
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  res = std::move(*result->mutable_response());

  if (result->code() == crow::status::NO_CONTENT ||
      result->code() == crow::status::NOT_MODIFIED) {
    if (workstation.container().status() != CONTAINER_STATE_EXITED) {
      auto updated = workstation.container();
      updated.set_status(CONTAINER_STATE_EXITED);
      SyncWorkstationContainerStatus(mongodb_helper_.get(),
                                     req.workstation_id(), updated);
    }
  }
  return static_cast<crow::status>(result->code());
}

crow::status Server::RestartContainerHandler(const RestartContainerRequest &req,
                                             RestartContainerResponse &res) {
  WorkstationInfo workstation;
  if (!mongodb_helper_->GetWorkstation(req.workstation_id(), workstation)) {
    return crow::status::NOT_FOUND;
  }
  if (!workstation.has_container()) {
    return crow::status::NOT_FOUND;
  }

  const auto connection =
      tunnel_registry_->GetByWorkstationId(req.workstation_id());
  if (!connection) {
    return crow::status::NOT_FOUND;
  }

  RestartContainerRequest real_req = req;
  real_req.set_id(workstation.container().name());
  auto result = connection->RestartContainer(real_req);
  if (!result) {
    LOG(ERROR) << "重启容器失败: agent 无响应";
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  res = std::move(*result->mutable_response());

  if (result->code() == crow::status::NO_CONTENT ||
      result->code() == crow::status::NOT_MODIFIED) {
    if (workstation.container().status() != CONTAINER_STATE_RUNNING) {
      auto updated = workstation.container();
      updated.set_status(CONTAINER_STATE_RUNNING);
      SyncWorkstationContainerStatus(mongodb_helper_.get(),
                                     req.workstation_id(), updated);
    }
  }
  return static_cast<crow::status>(result->code());
}

crow::status Server::DeleteContainerHandler(const DeleteContainerRequest &req,
                                            DeleteContainerResponse &res) {
  WorkstationInfo workstation;
  if (!mongodb_helper_->GetWorkstation(req.workstation_id(), workstation)) {
    return crow::status::NOT_FOUND;
  }
  if (!workstation.has_container()) {
    return crow::status::NOT_FOUND;
  }

  const auto connection =
      tunnel_registry_->GetByWorkstationId(req.workstation_id());
  if (!connection) {
    return crow::status::NOT_FOUND;
  }

  DeleteContainerRequest real_req = req;
  real_req.set_id(workstation.container().name());
  auto result = connection->DeleteContainer(real_req);
  if (!result) {
    LOG(ERROR) << "删除容器失败: agent 无响应";
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  res = std::move(*result->mutable_response());

  if (result->code() != crow::status::NO_CONTENT) {
    return static_cast<crow::status>(result->code());
  }

  if (!mongodb_helper_->DeleteContainer(req, res)) {
    LOG(ERROR) << "MongoDB删除工位容器失败";
    return crow::status::INTERNAL_SERVER_ERROR;
  }

  return crow::status::NO_CONTENT;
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
