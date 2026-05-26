#include "absl/log/log.h"
#include "server.hpp"

using grpc::Status;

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

  auto agent_client = GetAgentStubForWorkstation(req.workstation_id());

  if (!agent_client) {
    return crow::status::NOT_FOUND;
  }

  auto context = CreateGrpcClientContext();
  CreateContainerResult result;
  const Status status =
      agent_client->CreateContainer(context.get(), req, &result);
  if (!status.ok()) {
    LOG(ERROR) << "创建容器失败: " << status.error_message();
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  res = result.response();

  if (result.code() != crow::status::CREATED) {
    return static_cast<crow::status>(result.code());
  }

  if (!mongodb_helper_->CreateContainer(req, res)) {
    LOG(ERROR) << "MongoDB保存容器失败,回滚删除已创建的容器: " << res.id();
    DeleteContainerRequest rollback_req;
    rollback_req.set_id(res.id());
    rollback_req.set_workstation_id(req.workstation_id());
    DeleteContainerResult rollback_result;
    auto rollback_context = CreateGrpcClientContext();
    agent_client->DeleteContainer(rollback_context.get(), rollback_req,
                                  &rollback_result);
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

  auto agent_client = GetAgentStubForWorkstation(req.workstation_id());
  if (!agent_client) {
    return crow::status::NOT_FOUND;
  }

  auto context = CreateGrpcClientContext();
  StartContainerResult result;
  StartContainerRequest real_req = req;
  real_req.set_id(workstation.container().name());
  const Status status =
      agent_client->StartContainer(context.get(), real_req, &result);
  if (!status.ok()) {
    LOG(ERROR) << "启动容器失败: " << status.error_message();
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  res = result.response();

  if (result.code() == crow::status::NO_CONTENT ||
      result.code() == crow::status::NOT_MODIFIED) {
    if (workstation.container().status() != CONTAINER_STATE_RUNNING) {
      auto updated = workstation.container();
      updated.set_status(CONTAINER_STATE_RUNNING);
      SyncWorkstationContainerStatus(mongodb_helper_.get(),
                                     req.workstation_id(), updated);
    }
  }
  return static_cast<crow::status>(result.code());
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

  auto agent_client = GetAgentStubForWorkstation(req.workstation_id());
  if (!agent_client) {
    return crow::status::NOT_FOUND;
  }

  auto context = CreateGrpcClientContext();
  StopContainerResult result;
  StopContainerRequest real_req = req;
  real_req.set_id(workstation.container().name());
  const Status status =
      agent_client->StopContainer(context.get(), real_req, &result);
  if (!status.ok()) {
    LOG(ERROR) << "停止容器失败: " << status.error_message();
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  res = result.response();

  if (result.code() == crow::status::NO_CONTENT ||
      result.code() == crow::status::NOT_MODIFIED) {
    if (workstation.container().status() != CONTAINER_STATE_EXITED) {
      auto updated = workstation.container();
      updated.set_status(CONTAINER_STATE_EXITED);
      SyncWorkstationContainerStatus(mongodb_helper_.get(),
                                     req.workstation_id(), updated);
    }
  }
  return static_cast<crow::status>(result.code());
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

  auto agent_client = GetAgentStubForWorkstation(req.workstation_id());
  if (!agent_client) {
    return crow::status::NOT_FOUND;
  }

  auto context = CreateGrpcClientContext();
  RestartContainerResult result;
  RestartContainerRequest real_req = req;
  real_req.set_id(workstation.container().name());
  const Status status =
      agent_client->RestartContainer(context.get(), real_req, &result);
  if (!status.ok()) {
    LOG(ERROR) << "重启容器失败: " << status.error_message();
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  res = result.response();

  if (result.code() == crow::status::NO_CONTENT ||
      result.code() == crow::status::NOT_MODIFIED) {
    if (workstation.container().status() != CONTAINER_STATE_RUNNING) {
      auto updated = workstation.container();
      updated.set_status(CONTAINER_STATE_RUNNING);
      SyncWorkstationContainerStatus(mongodb_helper_.get(),
                                     req.workstation_id(), updated);
    }
  }
  return static_cast<crow::status>(result.code());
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

  auto agent_client = GetAgentStubForWorkstation(req.workstation_id());
  if (!agent_client) {
    return crow::status::NOT_FOUND;
  }

  auto context = CreateGrpcClientContext();
  DeleteContainerResult result;
  DeleteContainerRequest real_req = req;
  real_req.set_id(workstation.container().name());
  const Status status =
      agent_client->DeleteContainer(context.get(), real_req, &result);
  if (!status.ok()) {
    LOG(ERROR) << "删除容器失败: " << status.error_message();
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  res = result.response();

  if (result.code() != crow::status::NO_CONTENT) {
    return static_cast<crow::status>(result.code());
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
