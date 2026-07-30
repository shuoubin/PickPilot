#include <cerrno>
#include <fstream>
#include <functional>
#include <string>
#include <vector>

#include "absl/log/log.h"
#include "docker_container_util.hpp"
#include "tunnel_client.hpp"
#include "vip_state.hpp"

namespace greenseer {

namespace {

bool IsRunningLike(ContainerState state) {
  return state == CONTAINER_STATE_RUNNING ||
         state == CONTAINER_STATE_RESTARTING;
}

bool IsStoppedLike(ContainerState state) {
  return state == CONTAINER_STATE_EXITED || state == CONTAINER_STATE_CREATED ||
         state == CONTAINER_STATE_UNSPECIFIED;
}

bool WriteSleepingMarker(const std::string &path) {
  std::ofstream output(path, std::ios::trunc);
  if (!output) {
    LOG(ERROR) << "Failed to write sleeping marker: " << path;
    return false;
  }
  output << "1";
  return true;
}

bool RemoveSleepingMarker(const std::string &path) {
  if (path.empty()) {
    return true;
  }
  if (std::remove(path.c_str()) != 0 && errno != ENOENT) {
    LOG(ERROR) << "Failed to remove sleeping marker: " << path;
    return false;
  }
  return true;
}

bool IsSleepingMarkerPresent(const std::string &path) {
  const std::ifstream input(path);
  return input.good();
}

std::vector<std::string> CollectNecessiNames(
    const std::vector<NecessiContainer> &containers,
    const std::function<bool(ContainerState)> &predicate) {
  std::vector<std::string> names;
  for (const auto &[name, status] : containers) {
    if (predicate(status)) {
      names.push_back(name);
    }
  }
  return names;
}

}  // namespace

// Partial failures still mark the host sleeping so operators can finish cleanup
// manually; the API returns PARTIAL_CONTENT when container ops fail.
void TunnelClient::ServerSleep(ServerMessage &msg) {
  ClientMessage reply;
  reply.set_id(msg.id());
  auto &result = *reply.mutable_server_sleep();

  std::string error_message;

  const auto containers =
      ListNecessiContainers(options_->necessi_container_prefix);
  if (!containers.has_value()) {
    result.set_code(crow::status::INTERNAL_SERVER_ERROR);
    result.set_message("枚举容器失败");
    result.set_stopped_containers(0);
    Send(reply);
    return;
  }

  const auto to_stop = CollectNecessiNames(*containers, IsRunningLike);
  const auto stop_result = RunContainerOps(
      to_stop,
      [](const std::string &name) { return StopContainerByName(name); },
      "停止容器失败: ");
  error_message += stop_result.errors;

  if (!options_->keepalived_container_name.empty()) {
    if (!StopContainerByName(options_->keepalived_container_name)) {
      error_message += "停止 keepalived 失败; ";
    }
  }

  ClearVipStateDir(options_->vip_state_dir);
  InvalidateVipStateCache();
  WriteSleepingMarker(options_->host_sleeping_marker_path);

  ReportContainerState(true);
  SendHeartbeat(ClientMessage::kHealthCheck);

  if (!error_message.empty()) {
    result.set_code(crow::status::PARTIAL_CONTENT);
    result.set_message(error_message);
  } else {
    result.set_code(0);
    result.set_message("休眠成功");
  }
  result.set_stopped_containers(stop_result.success_count);
  Send(reply);
}

void TunnelClient::ServerWake(ServerMessage &msg) {
  ClientMessage reply;
  reply.set_id(msg.id());
  auto &result = *reply.mutable_server_wake();

  std::string error_message;
  int started = 0;

  if (!options_->keepalived_container_name.empty()) {
    if (!StartContainerByName(options_->keepalived_container_name)) {
      error_message += "启动 keepalived 失败; ";
    }
  }

  const auto active_vips = ReadActiveVipsFromStateDir(options_->vip_state_dir);
  for (const auto &vip : active_vips) {
    result.add_vips(vip);
  }

  const auto containers =
      ListNecessiContainers(options_->necessi_container_prefix);
  if (!containers.has_value()) {
    result.set_code(crow::status::INTERNAL_SERVER_ERROR);
    result.set_message("枚举容器失败");
    result.set_started_containers(started);
    Send(reply);
    return;
  }

  const auto to_start = CollectNecessiNames(*containers, IsStoppedLike);
  const auto start_result = RunContainerOps(
      to_start,
      [](const std::string &name) { return StartContainerByName(name); },
      "启动容器失败: ");
  started = start_result.success_count;
  error_message += start_result.errors;

  RemoveSleepingMarker(options_->host_sleeping_marker_path);
  ReportContainerState(true);
  SendHeartbeat(ClientMessage::kHealthCheck);

  if (!error_message.empty()) {
    result.set_code(crow::status::PARTIAL_CONTENT);
    result.set_message(error_message);
  } else {
    result.set_code(0);
    result.set_message("唤醒成功");
  }
  result.set_started_containers(started);
  Send(reply);
}

bool TunnelClient::IsHostSleeping() const {
  return IsSleepingMarkerPresent(options_->host_sleeping_marker_path);
}

}  // namespace greenseer
