#include "docker_container_util.hpp"

#include "crow.h"
#include "docker_client.hpp"
#include "docker_name_util.hpp"

namespace greenseer {

bool IsRunningLike(ContainerState state) {
  return state == CONTAINER_STATE_RUNNING ||
         state == CONTAINER_STATE_RESTARTING;
}

bool IsStoppedLike(ContainerState state) {
  return state == CONTAINER_STATE_EXITED || state == CONTAINER_STATE_CREATED ||
         state == CONTAINER_STATE_UNSPECIFIED;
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

bool StopContainerByName(const std::string &name,
                         StopContainerResult *result_out) {
  StopContainerRequest req;
  req.set_id(name);
  StopContainerResult local_result;
  StopContainerResult &result =
      result_out != nullptr ? *result_out : local_result;
  DockerClient::GetInstance().StopContainer(req, result);
  return result.code() == crow::status::NO_CONTENT ||
         result.code() == crow::status::NOT_MODIFIED ||
         result.code() == crow::status::NOT_FOUND;
}

bool StartContainerByName(const std::string &name,
                          StartContainerResult *result_out) {
  StartContainerRequest req;
  req.set_id(name);
  StartContainerResult local_result;
  StartContainerResult &result =
      result_out != nullptr ? *result_out : local_result;
  DockerClient::GetInstance().StartContainer(req, result);
  return result.code() == crow::status::NO_CONTENT ||
         result.code() == crow::status::NOT_MODIFIED;
}

bool RestartContainerByName(const std::string &name,
                            RestartContainerResult *result_out) {
  RestartContainerRequest req;
  req.set_id(name);
  RestartContainerResult local_result;
  RestartContainerResult &result =
      result_out != nullptr ? *result_out : local_result;
  DockerClient::GetInstance().RestartContainer(req, result);
  return result.code() == crow::status::NO_CONTENT ||
         result.code() == crow::status::NOT_MODIFIED;
}

std::vector<NecessiContainer> CollectNecessiContainers(
    const google::protobuf::RepeatedPtrField<ListContainerStateResponse::Item>
        &containers,
    const std::string &prefix) {
  std::vector<NecessiContainer> result;
  for (const auto &item : containers) {
    const std::string name = NormalizeDockerName(item.name());
    if (!StartsWithPrefix(name, prefix)) {
      continue;
    }
    result.emplace_back(name, item.status());
  }
  return result;
}

std::optional<std::vector<NecessiContainer>> ListNecessiContainers(
    const std::string &prefix) {
  ListContainerStateResult list_result;
  DockerClient::GetInstance().ListContainerState(list_result);
  if (list_result.code() != crow::status::OK) {
    return std::nullopt;
  }
  return CollectNecessiContainers(list_result.response().containers(), prefix);
}

}  // namespace greenseer
