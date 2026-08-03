#include "absl/log/log.h"
#include "docker_container_util.hpp"
#include "tunnel_client.hpp"

namespace greenseer {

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

  ReportContainerState(true);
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

  ReportContainerState(true);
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

  ReportContainerState(true);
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

  ReportContainerState(true);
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
      res.code() != crow::status::NOT_MODIFIED &&
      /* 不存在容器时应继续，保证mongodb中条目被删除 */
      res.code() != crow::status::NOT_FOUND) {
    Send(reply);
    return;
  }

  if (!mongodb_helper_->DeleteContainer(req, api_res)) {
    res.set_code(crow::status::INTERNAL_SERVER_ERROR);
    api_res.set_message("MongoDB删除容器失败");
    Send(reply);
    return;
  }

  ReportContainerState(true);
  res.set_code(crow::status::NO_CONTENT);
  Send(reply);
}

std::optional<google::protobuf::Empty> TunnelClient::ReportContainerState(
    bool fire_and_forget, std::chrono::milliseconds timeout) {
  ClientMessage request;
  request.set_id(pending_.NextId());
  if (!QueryContainerState(*request.mutable_container_report())) {
    return std::nullopt;
  }
  {
    const std::lock_guard lock(pending_.Mutex());
    last_container_report_ = std::chrono::steady_clock::now();
  }

  if (fire_and_forget) {
    Send(request);
    return google::protobuf::Empty{};
  }
  auto reply =
      SendWaitReceive(request, ServerMessage::kContainerReport, timeout);
  if (!reply) {
    return std::nullopt;
  }
  return reply->container_report();
}

bool TunnelClient::QueryContainerState(ContainerStateReportRequest &msg) {
  ListContainerStateResult res;
  DockerClient::GetInstance().ListContainerState(res);
  if (res.code() != crow::status::OK) {
    LOG(ERROR) << "枚举Docker容器失败，code = " << res.code() << "， message"
               << res.response().message();
    return false;
  }

  const auto vip = ResolveVip();
  if (vip.has_value()) {
    if (!mongodb_helper_->ListContainer(*vip, msg)) {
      LOG(ERROR) << "查询数据库失败";
      return false;
    }

    std::unordered_map<std::string_view, ContainerState> name_to_state{};
    for (const auto &item : res.response().containers()) {
      name_to_state.insert(
          std::make_pair(std::string_view{item.name()}, item.status()));
    }

    for (auto &cont : *msg.mutable_containers()) {
      const auto iter = name_to_state.find(cont.name());
      if (iter != name_to_state.end()) {
        cont.set_status(iter->second);
      }
    }
    return true;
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