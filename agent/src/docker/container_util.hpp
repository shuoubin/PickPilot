#pragma once

#include "docker_client.hpp"

namespace greenseer {

// 资源字段仅在运行态且 stats 采集成功时非 0（见 CollectContainerResourceUsage）
struct NecessiContainer {
  std::string name;
  ContainerState status = CONTAINER_STATE_UNSPECIFIED;
  double cpu_percent = 0.0;
  uint64_t memory_used_bytes = 0;
  uint64_t memory_limit_bytes = 0;
};

bool IsRunningLike(ContainerState state);
bool IsStoppedLike(ContainerState state);

template <typename F>
std::vector<std::string> CollectNecessiNames(
    const std::vector<NecessiContainer> &containers, F &&predicate) {
  std::vector<std::string> names;
  for (const auto &container : containers) {
    if (predicate(container.status)) {
      names.push_back(container.name);
    }
  }
  return names;
}

bool StopContainerByName(const std::string &name);
bool StartContainerByName(const std::string &name);
bool RestartContainerByName(const std::string &name);

// 枚举指定前缀的 necessi 容器；docker 列表失败时返回 nullopt
std::optional<std::vector<NecessiContainer>> ListNecessiContainers(
    const std::string &prefix);

// 为运行态（RUNNING/RESTARTING）容器补齐资源用量；单容器失败保持 0。
// 带总预算保护（约 4s）：多个挂起容器不会拖垮 5s 上报周期
void CollectContainerResourceUsage(std::vector<NecessiContainer> &containers);

}  // namespace greenseer
