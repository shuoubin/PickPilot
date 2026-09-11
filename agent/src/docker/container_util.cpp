#include "container_util.hpp"

#include <crow/common.h>

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "docker/docker_client.hpp"
#include "name_util.hpp"
#include "system/system_usage.hpp"

namespace greenseer {

// docker 对无内存限制的容器返回 limit≈2^63（max int64），docker stats 将其
// 显示为宿主机总内存，这里对齐：limit >= 2^60（1 EiB，实际不会有人设这么高）
// 视为无限制，替换为宿主机总内存
constexpr uint64_t kUnlimitedMemoryLimit = uint64_t{1} << 60;

bool IsRunningLike(ContainerState state) {
  return state == CONTAINER_STATE_RUNNING ||
         state == CONTAINER_STATE_RESTARTING ||
         // running 的 healthcheck 细分仍属运行态：stats 采集、sleep/wake、
         // 软交接验证等运行态语义不受健康检查结果影响
         state == CONTAINER_STATE_HEALTHY || state == CONTAINER_STATE_UNHEALTHY;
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
  // 无限制容器 limit 的替换值：宿主总内存，整个周期读一次、所有容器共用；
  // 读取失败（0）则无限制容器 limit 置 0，退化为"无资源数据"语义
  const uint64_t host_total_bytes =
      SystemUsageCollector::CollectMemoryUsage().total_bytes;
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
      container.memory_limit_bytes =
          stats_result.memory_limit_bytes >= kUnlimitedMemoryLimit
              ? host_total_bytes
              : stats_result.memory_limit_bytes;
    }
  }
}

}  // namespace greenseer
