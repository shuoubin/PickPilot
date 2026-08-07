#pragma once

#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "agent.pb.h"

namespace greenseer {

using NecessiContainer = std::pair<std::string, ContainerState>;

bool IsRunningLike(ContainerState state);
bool IsStoppedLike(ContainerState state);

template <typename F>
std::vector<std::string> CollectNecessiNames(
    const std::vector<NecessiContainer> &containers, F &&predicate) {
  std::vector<std::string> names;
  for (const auto &[name, status] : containers) {
    if (predicate(status)) {
      names.push_back(name);
    }
  }
  return names;
}

bool StopContainerByName(const std::string &name,
                         StopContainerResult *result_out = nullptr);
bool StartContainerByName(const std::string &name,
                          StartContainerResult *result_out = nullptr);
bool RestartContainerByName(const std::string &name,
                            RestartContainerResult *result_out = nullptr);

std::vector<NecessiContainer> CollectNecessiContainers(
    const google::protobuf::RepeatedPtrField<ListContainerStateResponse::Item>
        &containers,
    const std::string &prefix);

std::optional<std::vector<NecessiContainer>> ListNecessiContainers(
    const std::string &prefix);

}  // namespace greenseer
