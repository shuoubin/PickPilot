#include "absl/log/log.h"
#include "docker_container_util.hpp"
#include "necessi_container_name.hpp"
#include "tunnel_client.hpp"

namespace greenseer {

void TunnelClient::CreateContainer(ServerMessage &msg) {
  ClientMessage reply;
  reply.set_id(msg.id());

  auto &req = *msg.mutable_create_container();
  auto &res = *reply.mutable_create_container();
  auto &api_res = *res.mutable_response();

  // Check for existing necessi container for this workstation via Docker
  const auto parts =
      ParseNecessiContainerName(req.name(), options_->necessi_container_prefix);
  if (parts) {
    const auto docker_containers =
        ListNecessiContainers(options_->necessi_container_prefix);
    if (docker_containers) {
      for (const auto &[name, state] : *docker_containers) {
        if (IsNecessiContainerForWorkstation(name,
                                             options_->necessi_container_prefix,
                                             parts->workstation_name)) {
          api_res.set_message("工位已有容器，请先删除后再创建");
          res.set_code(crow::status::CONFLICT);
          Send(reply);
          return;
        }
      }
    }
  }

  DockerClient::GetInstance().CreateContainer(req, res);
  if (!IsHttpSucceeded(res.code())) {
    Send(reply);
    return;
  }

  timer_container_->Wake();
  res.set_code(crow::status::CREATED);
  Send(reply);
}

void TunnelClient::StartContainer(ServerMessage &msg) {
  ClientMessage reply;
  reply.set_id(msg.id());

  auto &req = *msg.mutable_start_container();
  auto &res = *reply.mutable_start_container();

  DockerClient::GetInstance().StartContainer(req, res);
  if (!IsHttpSucceeded(res.code()) &&
      res.code() != crow::status::NOT_MODIFIED) {
    Send(reply);
    return;
  }

  timer_container_->Wake();
  Send(reply);
}

void TunnelClient::StopContainer(ServerMessage &msg) {
  ClientMessage reply;
  reply.set_id(msg.id());

  auto &req = *msg.mutable_stop_container();
  auto &res = *reply.mutable_stop_container();

  DockerClient::GetInstance().StopContainer(req, res);
  if (!IsHttpSucceeded(res.code()) &&
      res.code() != crow::status::NOT_MODIFIED) {
    Send(reply);
    return;
  }

  timer_container_->Wake();
  Send(reply);
}

void TunnelClient::RestartContainer(ServerMessage &msg) {
  ClientMessage reply;
  reply.set_id(msg.id());

  auto &req = *msg.mutable_restart_container();
  auto &res = *reply.mutable_restart_container();

  DockerClient::GetInstance().RestartContainer(req, res);
  if (!IsHttpSucceeded(res.code()) &&
      res.code() != crow::status::NOT_MODIFIED) {
    Send(reply);
    return;
  }

  timer_container_->Wake();
  Send(reply);
}

void TunnelClient::DeleteContainer(ServerMessage &msg) {
  ClientMessage reply;
  reply.set_id(msg.id());

  auto &req = *msg.mutable_delete_container();
  auto &res = *reply.mutable_delete_container();

  DockerClient::GetInstance().DeleteContainer(req, res);
  if (!IsHttpSucceeded(res.code()) &&
      res.code() != crow::status::NOT_MODIFIED &&
      res.code() != crow::status::NOT_FOUND) {
    Send(reply);
    return;
  }

  timer_container_->Wake();
  res.set_code(crow::status::NO_CONTENT);
  Send(reply);
}

bool TunnelClient::QueryContainerState(ContainerStateReportRequest &msg) {
  ListContainerStateResult res;
  DockerClient::GetInstance().ListContainerState(res);
  if (res.code() != crow::status::OK) {
    LOG(ERROR) << "ListContainerState failed, code: " << res.code()
               << ", message: " << res.response().message();
    return false;
  }

  msg.clear_containers();
  const auto necessi_containers = CollectNecessiContainers(
      res.response().containers(), options_->necessi_container_prefix);
  for (const auto &[name, status] : necessi_containers) {
    auto *cont = msg.add_containers();
    cont->set_name(name);
    cont->set_status(status);
  }
  return true;
}

}  // namespace greenseer