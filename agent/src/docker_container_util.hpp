#pragma once

#include "docker_client.hpp"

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
                         SimpleContainerResult *result_out = nullptr);
bool StartContainerByName(const std::string &name,
                          SimpleContainerResult *result_out = nullptr);
bool RestartContainerByName(const std::string &name,
                            SimpleContainerResult *result_out = nullptr);

// 枚举指定前缀的 necessi 容器；docker 列表失败时返回 nullopt
std::optional<std::vector<NecessiContainer>> ListNecessiContainers(
    const std::string &prefix);

}  // namespace greenseer
