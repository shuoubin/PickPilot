#include "container_util.hpp"

#include <crow/common.h>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <thread>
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
  // 无限制容器 limit 的替换值：宿主总内存，整个周期读一次、所有容器共用；
  // 读取失败（0）则无限制容器 limit 置 0，退化为"无资源数据"语义
  const uint64_t host_total_bytes =
      SystemUsageCollector::CollectMemoryUsage().total_bytes;

  std::vector<size_t> running_indices;
  running_indices.reserve(containers.size());
  for (size_t i = 0; i < containers.size(); ++i) {
    if (IsRunningLike(containers[i].status)) {
      running_indices.push_back(i);
    }
  }
  if (running_indices.empty()) {
    return;  // 非运行态发布 0，前端隐藏资源展示
  }

  // docker stats 单次约 1-2s（daemon 内两次采样求差），串行采集时容器一多
  // 就会超出上报周期；各容器 stats 相互独立，这里并发采集，总耗时约等于
  // 最慢的单次请求。并发上限避免容器数很多时线程/连接膨胀；
  // 单次请求仍受 docker_client 内 5s 超时约束
  constexpr size_t kMaxConcurrentStats = 8;
  const size_t worker_count =
      std::min(running_indices.size(), kMaxConcurrentStats);

  // 先取单例（内含 curl_global_init），确保工作线程创建前初始化完成；
  // 每个线程使用各自的 thread_local CURL 句柄，容器间无共享状态
  auto &docker = DockerClient::GetInstance();
  std::atomic<size_t> next{0};
  std::vector<std::thread> workers;
  workers.reserve(worker_count);
  for (size_t i = 0; i < worker_count; ++i) {
    workers.emplace_back([&] {
      while (true) {
        const size_t index = next.fetch_add(1);
        if (index >= running_indices.size()) {
          return;
        }
        // 每个元素只由一个工作线程写入，无需额外同步
        auto &container = containers[running_indices[index]];
        ContainerStatsResult stats_result;
        docker.ContainerStats(container.name, stats_result);
        if (IsHttpSucceeded(stats_result.code)) {
          container.cpu_percent = stats_result.cpu_percent;
          container.memory_used_bytes = stats_result.memory_used_bytes;
          container.memory_limit_bytes =
              stats_result.memory_limit_bytes >= kUnlimitedMemoryLimit
                  ? host_total_bytes
                  : stats_result.memory_limit_bytes;
        }
      }
    });
  }
  for (auto &worker : workers) {
    worker.join();
  }
}

}  // namespace greenseer
