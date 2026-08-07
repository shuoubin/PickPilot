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

}  // namespace

void TunnelClient::BatchStartOrStopContainer(
    const std::vector<std::string> &names, bool start_or_stop,
    std::string &error_msg, int &succeeded_count) {
  for (const auto &name : names) {
    bool ret = false;
    if (start_or_stop) {
      ret = RestartContainerByName(name);
    } else {
      ret = StopContainerByName(name);
    }

    if (ret) {
      ++succeeded_count;
    } else {
      error_msg += (start_or_stop ? "重启容器失败：" : "停止容器失败：");
      error_msg += name;
      error_msg += "；";
    }
  }
}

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

  int succeeded_count{};
  BatchStartOrStopContainer(CollectNecessiNames(*containers, IsRunningLike),
                            false /*stop*/, error_message, succeeded_count);

  if (!options_->keepalived_container_name.empty()) {
    if (!StopContainerByName(options_->keepalived_container_name)) {
      error_message += "停止keepalived失败; ";
    }
  }

  ClearVipStateDir(options_->vip_state_dir);
  InvalidateVipStateCache();
  WriteSleepingMarker(options_->host_sleeping_marker_path);

  timer_health_->Wake();
  timer_container_->Wake();

  if (!error_message.empty()) {
    result.set_code(crow::status::PARTIAL_CONTENT);
    result.set_message(error_message);
  } else {
    result.set_code(0);
    result.set_message("休眠成功");
  }
  result.set_stopped_containers(succeeded_count);
  Send(reply);
}

void TunnelClient::ServerWake(ServerMessage &msg) {
  ClientMessage reply;
  reply.set_id(msg.id());
  auto &result = *reply.mutable_server_wake();

  std::string error_message;

  if (!options_->keepalived_container_name.empty()) {
    if (!RestartContainerByName(options_->keepalived_container_name)) {
      error_message += "重启keepalived失败; ";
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
    result.set_started_containers(0);
    Send(reply);
    return;
  }

  int succeeded_count{};
  BatchStartOrStopContainer(CollectNecessiNames(*containers, IsStoppedLike),
                            true /*start*/, error_message, succeeded_count);

  RemoveSleepingMarker(options_->host_sleeping_marker_path);
  timer_health_->Wake();
  timer_container_->Wake();

  if (!error_message.empty()) {
    result.set_code(crow::status::PARTIAL_CONTENT);
    result.set_message(error_message);
  } else {
    result.set_code(0);
    result.set_message("唤醒成功");
  }
  result.set_started_containers(succeeded_count);
  Send(reply);
}

bool TunnelClient::IsHostSleeping() const {
  return IsSleepingMarkerPresent(options_->host_sleeping_marker_path);
}

}  // namespace greenseer
