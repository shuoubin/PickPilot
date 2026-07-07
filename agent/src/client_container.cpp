#include "absl/log/log.h"
#include "tunnel_client.hpp"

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

void TunnelClient::CreateContainer(ServerMessage &msg) {
  ClientMessage reply;
  reply.set_id(msg.id());

  auto &req = *msg.mutable_create_container();
  auto &res = *reply.mutable_create_container();
  auto &api_res = *res.mutable_response();

  if (mongodb_helper_->CountContainersByWorkstationId(req.workstation_id()) >
      0) {
    api_res.set_message("工位已有容器，请先删除后再创建");
    res.set_code(crow::status::CONFLICT);
    Send(reply);
    return;
  }

  DockerClient::GetInstance().CreateContainer(req, res);
  if (!IsHttpSucceeded(res.code())) {
    Send(reply);
    return;
  }

  if (!mongodb_helper_->CreateContainer(req, api_res)) {
    LOG(ERROR) << "MongoDB保存容器失败，回滚删除已创建的容器: " << api_res.id();

    DeleteContainerRequest del_req;
    DeleteContainerResult del_res;
    del_req.set_id(api_res.id());
    del_req.set_workstation_id(req.workstation_id());
    DockerClient::GetInstance().DeleteContainer(del_req, del_res);

    api_res.set_message("MongoDB保存容器失败");
    res.set_code(crow::status::INTERNAL_SERVER_ERROR);
    Send(reply);
    return;
  }

  res.set_code(crow::status::CREATED);
  Send(reply);
}

void TunnelClient::StartContainer(ServerMessage &msg) {
  ClientMessage reply;
  reply.set_id(msg.id());

  auto &req = *msg.mutable_start_container();
  auto &res = *reply.mutable_start_container();
  auto &api_res = *res.mutable_response();

  WorkstationInfo workstation;
  if (!mongodb_helper_->GetWorkstation(req.workstation_id(), workstation)) {
    res.set_code(crow::status::NOT_FOUND);
    api_res.set_message("工位不存在");
    Send(reply);
    return;
  }
  if (!workstation.has_container()) {
    res.set_code(crow::status::NOT_FOUND);
    api_res.set_message("工位未创建容器");
    Send(reply);
    return;
  }

  req.set_id(workstation.container().name());
  DockerClient::GetInstance().StartContainer(req, res);
  if (!IsHttpSucceeded(res.code()) &&
      res.code() != crow::status::NOT_MODIFIED) {
    Send(reply);
    return;
  }

  if (res.code() == crow::status::NO_CONTENT ||
      res.code() == crow::status::NOT_MODIFIED) {
    if (workstation.container().status() != CONTAINER_STATE_RUNNING) {
      auto updated = workstation.container();
      updated.set_status(CONTAINER_STATE_RUNNING);
      SyncWorkstationContainerStatus(mongodb_helper_.get(),
                                     req.workstation_id(), updated);
    }
  }

  Send(reply);
}

void TunnelClient::StopContainer(ServerMessage &msg) {
  ClientMessage reply;
  reply.set_id(msg.id());

  auto &req = *msg.mutable_stop_container();
  auto &res = *reply.mutable_stop_container();
  auto &api_res = *res.mutable_response();

  WorkstationInfo workstation;
  if (!mongodb_helper_->GetWorkstation(req.workstation_id(), workstation)) {
    res.set_code(crow::status::NOT_FOUND);
    api_res.set_message("工位不存在");
    Send(reply);
    return;
  }
  if (!workstation.has_container()) {
    res.set_code(crow::status::NOT_FOUND);
    api_res.set_message("工位未创建容器");
    Send(reply);
    return;
  }

  req.set_id(workstation.container().name());
  DockerClient::GetInstance().StopContainer(req, res);
  if (!IsHttpSucceeded(res.code()) &&
      res.code() != crow::status::NOT_MODIFIED) {
    Send(reply);
    return;
  }

  if (res.code() == crow::status::NO_CONTENT ||
      res.code() == crow::status::NOT_MODIFIED) {
    if (workstation.container().status() != CONTAINER_STATE_EXITED) {
      auto updated = workstation.container();
      updated.set_status(CONTAINER_STATE_EXITED);
      SyncWorkstationContainerStatus(mongodb_helper_.get(),
                                     req.workstation_id(), updated);
    }
  }

  Send(reply);
}

void TunnelClient::RestartContainer(ServerMessage &msg) {
  ClientMessage reply;
  reply.set_id(msg.id());

  auto &req = *msg.mutable_restart_container();
  auto &res = *reply.mutable_restart_container();
  auto &api_res = *res.mutable_response();

  WorkstationInfo workstation;
  if (!mongodb_helper_->GetWorkstation(req.workstation_id(), workstation)) {
    res.set_code(crow::status::NOT_FOUND);
    api_res.set_message("工位不存在");
    Send(reply);
    return;
  }
  if (!workstation.has_container()) {
    res.set_code(crow::status::NOT_FOUND);
    api_res.set_message("工位未创建容器");
    Send(reply);
    return;
  }

  req.set_id(workstation.container().name());
  DockerClient::GetInstance().RestartContainer(req, res);
  if (!IsHttpSucceeded(res.code()) &&
      res.code() != crow::status::NOT_MODIFIED) {
    Send(reply);
    return;
  }

  if (res.code() == crow::status::NO_CONTENT ||
      res.code() == crow::status::NOT_MODIFIED) {
    if (workstation.container().status() != CONTAINER_STATE_RUNNING) {
      auto updated = workstation.container();
      updated.set_status(CONTAINER_STATE_RUNNING);
      SyncWorkstationContainerStatus(mongodb_helper_.get(),
                                     req.workstation_id(), updated);
    }
  }

  Send(reply);
}

void TunnelClient::DeleteContainer(ServerMessage &msg) {
  ClientMessage reply;
  reply.set_id(msg.id());

  auto &req = *msg.mutable_delete_container();
  auto &res = *reply.mutable_delete_container();
  auto &api_res = *res.mutable_response();

  WorkstationInfo workstation;
  if (!mongodb_helper_->GetWorkstation(req.workstation_id(), workstation)) {
    res.set_code(crow::status::NOT_FOUND);
    api_res.set_message("工位不存在");
    Send(reply);
    return;
  }
  if (!workstation.has_container()) {
    res.set_code(crow::status::NOT_FOUND);
    api_res.set_message("工位未创建容器");
    Send(reply);
    return;
  }

  req.set_id(workstation.container().name());
  DockerClient::GetInstance().DeleteContainer(req, res);
  if (!IsHttpSucceeded(res.code()) &&
      res.code() != crow::status::NOT_MODIFIED) {
    Send(reply);
    return;
  }

  if (!mongodb_helper_->DeleteContainer(req, api_res)) {
    res.set_code(crow::status::INTERNAL_SERVER_ERROR);
    api_res.set_message("MongoDB删除容器失败");
    Send(reply);
    return;
  }

  res.set_code(crow::status::NO_CONTENT);
  Send(reply);
}

}  // namespace greenseer