#include <unordered_map>
#include <vector>

#include "absl/log/log.h"
#include "google/protobuf/empty.pb.h"
#include "server.hpp"

using grpc::ClientContext;
using grpc::Status;

namespace greenseer {

std::unique_ptr<ClientContext> CreateGrpcClientContext() {
  auto context = std::make_unique<ClientContext>();
  context->set_deadline(std::chrono::system_clock::now() +
                        std::chrono::seconds(kGrpcTimeout));
  return context;
}

crow::status Server::ListContainerHandler(GetContainerResponse &res) {
  if (!mongodb_helper_->ListContainers(res)) {
    return crow::status::INTERNAL_SERVER_ERROR;
  }

  // 先按工作站聚合容器下标，便于后续把同一 server 的容器合并处理。
  std::unordered_map<std::string, std::vector<int>> ws_to_indices;
  for (int i = 0; i < res.containers_size(); ++i) {
    ws_to_indices[res.containers(i).workstation_id()].push_back(i);
  }

  auto mark_indices_as_unspecified = [&res](const std::vector<int> &indices) {
    for (const int idx : indices) {
      res.mutable_containers(idx)->set_status(
          ContainerState::CONTAINER_STATE_UNSPECIFIED);
    }
  };

  std::unordered_map<std::string, std::vector<int>> server_to_indices;
  // TODO(optimize): workstation >= 100 或 MongoDB 延迟明显上升时，
  // 引入 BatchGetWorkstations/BatchGetServers 以替代逐条查询。
  for (const auto &entry : ws_to_indices) {
    const std::string &ws_id = entry.first;
    WorkstationInfo workstation;
    if (!mongodb_helper_->GetWorkstation(ws_id, workstation)) {
      LOG(WARNING) << "获取工作站失败，无法查询容器状态: " << ws_id;
      mark_indices_as_unspecified(entry.second);
      continue;
    }
    if (workstation.server_id().empty()) {
      LOG(WARNING) << "工作站缺少 server_id，无法查询容器状态: " << ws_id;
      mark_indices_as_unspecified(entry.second);
      continue;
    }
    auto &indices = server_to_indices[workstation.server_id()];
    indices.insert(indices.end(), entry.second.begin(), entry.second.end());
  }

  for (const auto &entry : server_to_indices) {
    const std::string &server_id = entry.first;
    const auto &indices = entry.second;
    ServerInfo server;
    if (!mongodb_helper_->GetServer(server_id, server)) {
      LOG(WARNING) << "获取服务器失败，无法查询容器状态: " << server_id;
      mark_indices_as_unspecified(indices);
      continue;
    }
    auto agent_client = agent_node_manager_->GetStubForServer(
        server.id(), server.ip(), server.port());
    if (!agent_client) {
      mark_indices_as_unspecified(indices);
      continue;
    }

    grpc::ClientContext list_ctx;
    list_ctx.set_deadline(std::chrono::system_clock::now() +
                          std::chrono::seconds(kGrpcTimeout));
    ListContainerStateResult list_result;
    const Status rpc_status = agent_client->ListContainerState(
        &list_ctx, google::protobuf::Empty::default_instance(), &list_result);
    if (!rpc_status.ok()) {
      LOG(ERROR) << "获取容器状态失败: " << rpc_status.error_message()
                 << " server_id: " << server_id;
      mark_indices_as_unspecified(indices);
      continue;
    }
    std::unordered_map<std::string, ContainerState> id_to_state;
    for (const auto &info : list_result.response().containers()) {
      id_to_state[info.id()] = info.status();
    }
    for (int const idx : indices) {
      ContainerInfo *container = res.mutable_containers(idx);
      auto state_lookup = id_to_state.find(container->id());
      if (state_lookup != id_to_state.end()) {
        container->set_status(state_lookup->second);
      }
    }
  }

  return crow::status::OK;
}

crow::status Server::CreateContainerHandler(const CreateContainerRequest &req,
                                            CreateContainerResponse &res) {
  auto agent_client = GetAgentStubForWorkstation(req.workstation_id());

  // 如果代理节点不存在，则返回404
  if (!agent_client) {
    return crow::status::NOT_FOUND;
  }

  // 调用代理节点创建容器,如果代理节点调用失败则返回500
  auto context = CreateGrpcClientContext();
  CreateContainerResult result;
  const Status status =
      agent_client->CreateContainer(context.get(), req, &result);
  if (!status.ok()) {
    LOG(ERROR) << "创建容器失败: " << status.error_message();
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  res = result.response();

  // 如果代理节点创建容器失败，则返回错误码
  if (result.code() != crow::status::CREATED) {
    return static_cast<crow::status>(result.code());
  }

  // 如果代理节点创建容器成功，则将容器信息保存到MongoDB,如果保存失败则返回500
  if (!mongodb_helper_->CreateContainer(req, res, res.id())) {
    LOG(ERROR) << "MongoDB保存容器失败,回滚删除已创建的容器: " << res.id();
    // 尝试删除已创建的容器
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
  auto agent_client = GetAgentStubForWorkstation(req.workstation_id());
  // 如果代理节点不存在，则返回404
  if (!agent_client) {
    return crow::status::NOT_FOUND;
  }

  // 调用代理节点启动容器,如果代理节点调用失败则返回500
  auto context = CreateGrpcClientContext();
  StartContainerResult result;
  const Status status =
      agent_client->StartContainer(context.get(), req, &result);
  if (!status.ok()) {
    LOG(ERROR) << "启动容器失败: " << status.error_message();
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  res = result.response();

  return static_cast<crow::status>(result.code());
}

crow::status Server::StopContainerHandler(const StopContainerRequest &req,
                                          StopContainerResponse &res) {
  auto agent_client = GetAgentStubForWorkstation(req.workstation_id());
  // 如果代理节点不存在，则返回404
  if (!agent_client) {
    return crow::status::NOT_FOUND;
  }

  auto context = CreateGrpcClientContext();
  StopContainerResult result;
  const Status status =
      agent_client->StopContainer(context.get(), req, &result);
  if (!status.ok()) {
    LOG(ERROR) << "停止容器失败: " << status.error_message();
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  res = result.response();

  return static_cast<crow::status>(result.code());
}

crow::status Server::RestartContainerHandler(const RestartContainerRequest &req,
                                             RestartContainerResponse &res) {
  auto agent_client = GetAgentStubForWorkstation(req.workstation_id());
  // 如果代理节点不存在，则返回404
  if (!agent_client) {
    return crow::status::NOT_FOUND;
  }

  // 调用代理节点重启容器,如果代理节点调用失败则返回500
  auto context = CreateGrpcClientContext();
  RestartContainerResult result;
  const Status status =
      agent_client->RestartContainer(context.get(), req, &result);
  if (!status.ok()) {
    LOG(ERROR) << "重启容器失败: " << status.error_message();
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  res = result.response();

  return static_cast<crow::status>(result.code());
}

crow::status Server::DeleteContainerHandler(const DeleteContainerRequest &req,
                                            DeleteContainerResponse &res) {
  auto agent_client = GetAgentStubForWorkstation(req.workstation_id());

  // 如果代理节点不存在，则返回404
  if (!agent_client) {
    return crow::status::NOT_FOUND;
  }

  // 调用代理节点删除容器,如果代理节点调用失败则返回500
  auto context = CreateGrpcClientContext();
  DeleteContainerResult result;
  const Status status =
      agent_client->DeleteContainer(context.get(), req, &result);
  if (!status.ok()) {
    LOG(ERROR) << "删除容器失败: " << status.error_message();
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  res = result.response();

  // 如果代理节点删除容器失败，则返回错误码
  if (result.code() != crow::status::NO_CONTENT) {
    return static_cast<crow::status>(result.code());
  }

  // 如果MongoDB删除容器失败，则返回500
  if (!mongodb_helper_->DeleteContainer(req, res)) {
    LOG(ERROR) << "MongoDB删除容器失败";
    return crow::status::INTERNAL_SERVER_ERROR;
  }

  return crow::status::NO_CONTENT;
}

void Server::RegisterContainerAPI() {
  CROW_ROUTE((*app_), "/api/containers")
  ([this] {
    return GetHandler<GetContainerResponse>([this](GetContainerResponse &res) {
      return ListContainerHandler(res);
    });
  });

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
