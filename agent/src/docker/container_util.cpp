#include "container_util.hpp"

#include <crow/common.h>

#include <chrono>
#include <optional>
#include <string>
#include <vector>

#include "docker/docker_client.hpp"
#include "name_util.hpp"

namespace greenseer {

bool IsRunningLike(ContainerState state) {
  return state == CONTAINER_STATE_RUNNING ||
         state == CONTAINER_STATE_RESTARTING;
}

bool IsStoppedLike(ContainerState state) {
  return state == CONTAINER_STATE_EXITED || state == CONTAINER_STATE_CREATED ||
         state == CONTAINER_STATE_UNSPECIFIED;
}

bool StopContainerByName(const std::string &name) {
  SimpleContainerResult result;
  DockerClient::GetInstance().StopContainer(name, result);
  return result.code == crow::status::NO_CONTENT ||
         result.code == crow::status::NOT_MODIFIED ||
         result.code == crow::status::NOT_FOUND;
}

bool StartContainerByName(const std::string &name) {
  SimpleContainerResult result;
  DockerClient::GetInstance().StartContainer(name, result);
  return result.code == crow::status::NO_CONTENT ||
         result.code == crow::status::NOT_MODIFIED;
}

bool RestartContainerByName(const std::string &name) {
  SimpleContainerResult result;
  DockerClient::GetInstance().RestartContainer(name, result);
  return result.code == crow::status::NO_CONTENT ||
         result.code == crow::status::NOT_MODIFIED;
}

std::optional<std::vector<NecessiContainer>> ListNecessiContainers(
    const std::string &prefix) {
  ContainerListResult list_result;
  DockerClient::GetInstance().ListContainerState(list_result);
  if (list_result.code != crow::status::OK) {
    return std::nullopt;
  }
  std::vector<NecessiContainer> result;
  for (const auto &container : list_result.containers) {
    const std::string name = NormalizeDockerName(container.name);
    if (!StartsWithPrefix(name, prefix)) {
      continue;
    }
    result.push_back(NecessiContainer{name, container.status});
  }
  return result;
}

void CollectContainerResourceUsage(std::vector<NecessiContainer> &containers) {
  // 总预算：每容器上限 5s（docker_client 内），多容器串行时 4s 兜底，
  // 预算耗尽后剩余容器保持 0，仍正常上报 name+status
  const auto deadline =
      std::chrono::steady_clock::now() + std::chrono::seconds(4);
  for (auto &container : containers) {
    if (!IsRunningLike(container.status)) {
      continue;  // 非运行态发布 0，前端隐藏资源展示
    }
    if (std::chrono::steady_clock::now() > deadline) {
      break;
    }
    ContainerStatsResult stats_result;
    DockerClient::GetInstance().ContainerStats(container.name, stats_result);
    if (IsHttpSucceeded(stats_result.code)) {
      container.cpu_percent = stats_result.cpu_percent;
      container.memory_used_bytes = stats_result.memory_used_bytes;
      container.memory_limit_bytes = stats_result.memory_limit_bytes;
    }
  }
}

}  // namespace greenseer
