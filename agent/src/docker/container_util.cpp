#include "container_util.hpp"

#include <crow/common.h>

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
    result.emplace_back(name, container.status);
  }
  return result;
}

}  // namespace greenseer
