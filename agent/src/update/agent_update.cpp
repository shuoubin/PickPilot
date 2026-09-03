#include "agent_update.hpp"

#include <absl/log/log.h>
#include <crow/common.h>
#include <crow/json.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "docker/container_util.hpp"
#include "docker/docker_client.hpp"
#include "docker/name_util.hpp"

namespace greenseer {

namespace {

using crow::json::rvalue;
using crow::json::wvalue;

// MQTT 回复入队到 paho 异步线程发出之间的缓冲时间
constexpr std::chrono::seconds kReplyFlushDelay = std::chrono::seconds(2);

// 复制 rvalue 字符串数组；源不存在或非数组时返回 nullopt
std::optional<std::vector<std::string>> CopyStringList(const rvalue &src) {
  if (!src || src.t() != crow::json::type::List) {
    return std::nullopt;
  }
  std::vector<std::string> items;
  for (const auto &item : src) {
    items.emplace_back(item.s());
  }
  return items;
}

// crow rvalue 的 operator[] 在 key 缺失时抛异常（cannot find key），
// 用 has() 先判存在；父节点非对象/缺失返回 null rvalue
rvalue SafeGet(const rvalue &parent, const std::string &key) {
  return parent.has(key) ? parent[key] : rvalue{};
}

// 从 inspect 的 Config/HostConfig 段克隆 create 请求体（只复制可写入的
// 配置字段，剥离 Id/Created/State 等只读字段）。所有子字段访问经
// SafeGet（crow 的 operator[] 对缺失 key 直接抛异常）
void CloneConfigSection(const rvalue &inspect, wvalue &config) {
  const rvalue cfg = SafeGet(inspect, "Config");
  if (cfg) {
    if (const auto env = CopyStringList(SafeGet(cfg, "Env"))) {
      config["Env"] = *env;
    }
    if (const auto cmd = CopyStringList(SafeGet(cfg, "Cmd"))) {
      config["Cmd"] = *cmd;
    }
    if (const auto entrypoint = CopyStringList(SafeGet(cfg, "Entrypoint"))) {
      config["Entrypoint"] = *entrypoint;
    }
    // 标量字段仅复制非空值（inspect 对未设置的项返回空串，create 会拒绝）
    if (const rvalue working_dir = SafeGet(cfg, "WorkingDir")) {
      const std::string value = working_dir.s();
      if (!value.empty()) {
        config["WorkingDir"] = value;
      }
    }
    if (const rvalue user = SafeGet(cfg, "User")) {
      const std::string value = user.s();
      if (!value.empty()) {
        config["User"] = value;
      }
    }
    if (const rvalue stop_signal = SafeGet(cfg, "StopSignal")) {
      const std::string value = stop_signal.s();
      if (!value.empty()) {
        config["StopSignal"] = value;
      }
    }
    // Labels 必须保留：compose labels 是 docker compose 识别容器的依据
    if (const rvalue labels = SafeGet(cfg, "Labels")) {
      config["Labels"] = wvalue(labels);
    }
  }

  const rvalue host = SafeGet(inspect, "HostConfig");
  if (host) {
    if (const auto binds = CopyStringList(SafeGet(host, "Binds"))) {
      config["HostConfig"]["Binds"] = *binds;
    }
    if (const rvalue network_mode = SafeGet(host, "NetworkMode")) {
      // 空串 = daemon 默认（bridge），不显式复制（create 对空串报 400）
      const std::string value = network_mode.s();
      if (!value.empty()) {
        config["HostConfig"]["NetworkMode"] = value;
      }
    }
    if (const rvalue restart_policy = SafeGet(host, "RestartPolicy")) {
      config["HostConfig"]["RestartPolicy"] = wvalue(restart_policy);
    }
    if (const rvalue privileged = SafeGet(host, "Privileged")) {
      config["HostConfig"]["Privileged"] = privileged.b();
    }
    if (const rvalue shm_size = SafeGet(host, "ShmSize")) {
      config["HostConfig"]["ShmSize"] = shm_size.i();
    }
    if (const rvalue log_config = SafeGet(host, "LogConfig")) {
      config["HostConfig"]["LogConfig"] = wvalue(log_config);
    }
    if (const auto security_opt =
            CopyStringList(SafeGet(host, "SecurityOpt"))) {
      config["HostConfig"]["SecurityOpt"] = *security_opt;
    }
    if (const auto extra_hosts = CopyStringList(SafeGet(host, "ExtraHosts"))) {
      config["HostConfig"]["ExtraHosts"] = *extra_hosts;
    }
    if (const auto dns = CopyStringList(SafeGet(host, "Dns"))) {
      config["HostConfig"]["Dns"] = *dns;
    }
    if (const rvalue auto_remove = SafeGet(host, "AutoRemove")) {
      config["HostConfig"]["AutoRemove"] = auto_remove.b();
    }
    if (const rvalue readonly_rootfs = SafeGet(host, "ReadonlyRootfs")) {
      config["HostConfig"]["ReadonlyRootfs"] = readonly_rootfs.b();
    }
    // Mounts 是 create 的顶层字段（Binds 之外的卷挂载表达）
    if (const rvalue mounts = SafeGet(host, "Mounts")) {
      config["Mounts"] = wvalue(mounts);
    }
  }

  // 网络接入：按 NetworkSettings.Networks 重建 NetworkingConfig（含别名）。
  // host/none/container 网络模式不允许携带 NetworkingConfig（daemon 报
  // "invalid config for network host"）；其余模式（bridge/命名网络）按
  // Networks 条目重建。注意 host 模式容器的 Networks 里仍有 "host" 条目，
  // 不能只看 Networks 是否为空
  const std::string network_mode = [&] {
    const rvalue value = SafeGet(host, "NetworkMode");
    return value ? std::string(value.s()) : std::string{};
  }();
  const bool no_networking_config = network_mode == "host" ||
                                    network_mode == "none" ||
                                    network_mode.rfind("container:", 0) == 0;
  const rvalue networks =
      SafeGet(SafeGet(inspect, "NetworkSettings"), "Networks");
  if (!no_networking_config && networks &&
      networks.t() == crow::json::type::Object) {
    wvalue endpoints;
    for (const auto &network_name : networks.keys()) {
      const rvalue network = SafeGet(networks, network_name);
      if (!network) {
        continue;
      }
      wvalue endpoint;
      if (const auto aliases = CopyStringList(SafeGet(network, "Aliases"))) {
        endpoint["Aliases"] = *aliases;
      }
      endpoints[network_name] = std::move(endpoint);
    }
    if (endpoints.t() != crow::json::type::Null) {
      config["NetworkingConfig"]["EndpointsConfig"] = std::move(endpoints);
    }
  }
}

// inspect 中的 Created（UTC ISO8601，同格式可字典序比较）；失败返回空串
std::string CreatedOf(const std::string &config_json) {
  const rvalue data = crow::json::load(config_json);
  const rvalue created = SafeGet(data, "Created");
  if (!created) {
    return {};
  }
  return created.s();
}

bool IsRemovableStopped(ContainerState state) {
  return state == CONTAINER_STATE_EXITED || state == CONTAINER_STATE_CREATED;
}

}  // namespace

std::string SelfAgentContainerName(const std::string &prefix) {
  return prefix + "-" + GREENSSER_VERSION;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
std::string ResolveSelfAgentContainerName(const std::string &docker_host,
                                          const std::string &prefix) {
  std::string versioned_name = SelfAgentContainerName(prefix);
  ContainerListResult list_result;
  DockerClient::GetInstance(docker_host).ListContainerState(list_result);
  if (list_result.code != crow::status::OK) {
    return {};
  }
  bool legacy_found = false;
  for (const auto &container : list_result.containers) {
    const std::string name = NormalizeDockerName(container.name);
    if (name == versioned_name) {
      return versioned_name;
    }
    // 无版本号的纯前缀容器名按旧版容器处理（自更新起点）
    if (name == prefix) {
      legacy_found = true;
    }
  }
  return legacy_found ? prefix : std::string{};
}

// env/entrypoint/volumes 与 proto 三列表字段一一对应，调用点均具名传参
// NOLINTBEGIN(bugprone-easily-swappable-parameters)
void CollectAgentContainerConfig(const std::string &docker_host,
                                 const std::string &prefix,
                                 std::vector<std::string> &env,
                                 std::vector<std::string> &entrypoint,
                                 std::vector<std::string> &volumes) {
  const std::string self_name =
      ResolveSelfAgentContainerName(docker_host, prefix);
  if (self_name.empty()) {
    return;
  }
  ContainerConfigResult inspect_result;
  DockerClient::GetInstance(docker_host)
      .InspectContainerConfig(self_name, inspect_result);
  if (inspect_result.code != crow::status::OK) {
    LOG(WARNING) << "Collect agent container config failed: inspect "
                 << self_name << " (code " << inspect_result.code << ")";
    return;
  }
  const rvalue inspect = crow::json::load(inspect_result.config_json);
  if (!inspect) {
    return;
  }
  const rvalue cfg = SafeGet(inspect, "Config");
  const rvalue host = SafeGet(inspect, "HostConfig");
  if (const auto items = CopyStringList(SafeGet(cfg, "Env"))) {
    env = *items;
  }
  // 完整启动命令 = Entrypoint + Cmd 合并（compose 部署 flag 在 Entrypoint，
  // docker run 传参部署 flag 在 Cmd，统一合并供编辑）
  if (const auto items = CopyStringList(SafeGet(cfg, "Entrypoint"))) {
    entrypoint = *items;
  }
  if (const auto items = CopyStringList(SafeGet(cfg, "Cmd"))) {
    entrypoint.insert(entrypoint.end(), items->begin(), items->end());
  }
  if (const auto items = CopyStringList(SafeGet(host, "Binds"))) {
    volumes = *items;
  }
}
// NOLINTEND(bugprone-easily-swappable-parameters)

// inspect_json/new_image 语义固定（克隆源/新镜像），调用点均具名传参
// NOLINTBEGIN(bugprone-easily-swappable-parameters)
std::string BuildAgentContainerConfigFromInspect(
    const std::string &inspect_json, const std::string &new_image,
    const std::vector<std::string> &env,
    const std::vector<std::string> &entrypoint,
    const std::vector<std::string> &volumes) {
  const rvalue inspect = crow::json::load(inspect_json);
  if (!inspect) {
    return {};
  }
  wvalue config;
  config["Image"] = new_image;
  CloneConfigSection(inspect, config);

  // 三列表覆盖：空列表 = 继承克隆值，非空 = 完整替换对应字段。
  // entrypoint 非空时清空 Cmd（统一为完整启动命令形式，兼容两种部署形态）
  if (!env.empty()) {
    config["Env"] = env;
  }
  if (!entrypoint.empty()) {
    config["Entrypoint"] = entrypoint;
    config["Cmd"] = std::vector<std::string>{};
  }
  if (!volumes.empty()) {
    config["HostConfig"]["Binds"] = volumes;
  }
  return config.dump();
}
// NOLINTEND(bugprone-easily-swappable-parameters)

void GroomAgentContainers(const std::string &docker_host,
                          const std::string &prefix,
                          bool stop_running_duplicates) {
  // 裸二进制运行（宿主 docker 中无自身容器）时不清理，避免误伤
  const std::string self_name =
      ResolveSelfAgentContainerName(docker_host, prefix);
  if (self_name.empty()) {
    return;
  }
  const std::string versioned_prefix = prefix + "-";

  ContainerListResult list_result;
  DockerClient::GetInstance(docker_host).ListContainerState(list_result);
  if (list_result.code != crow::status::OK) {
    LOG(WARNING) << "Groom skipped: list containers failed (code "
                 << list_result.code << ")";
    return;
  }

  std::vector<DockerContainerInfo> others;
  for (const auto &container : list_result.containers) {
    const std::string name = NormalizeDockerName(container.name);
    // 匹配范围：版本化容器名 + 无版本号的旧版容器名（纯前缀，统一按旧版处理）
    if (!StartsWithPrefix(name, versioned_prefix) && name != prefix) {
      continue;
    }
    if (name == self_name) {
      continue;
    }
    others.push_back(container);
  }

  // 已停的：按 Created 倒序保留最近一个作回滚点，其余删除
  std::vector<std::pair<std::string, std::string>> stopped_created;
  std::vector<std::string> running_names;
  for (const auto &container : others) {
    if (IsRemovableStopped(container.status)) {
      ContainerConfigResult inspect_result;
      DockerClient::GetInstance(docker_host)
          .InspectContainerConfig(container.name, inspect_result);
      stopped_created.emplace_back(container.name,
                                   CreatedOf(inspect_result.config_json));
    } else if (IsRunningLike(container.status)) {
      running_names.push_back(container.name);
    }
  }
  std::sort(
      stopped_created.begin(), stopped_created.end(),
      [](const auto &lhs, const auto &rhs) { return lhs.second > rhs.second; });
  for (size_t i = 1; i < stopped_created.size(); ++i) {
    SimpleContainerResult remove_result;
    DockerClient::GetInstance(docker_host)
        .RemoveContainer(stopped_created[i].first, remove_result);
    if (remove_result.code != crow::status::NO_CONTENT) {
      LOG(WARNING) << "Groom failed to remove leftover agent container "
                   << stopped_created[i].first << ": " << remove_result.message;
    } else {
      LOG(INFO) << "Groom removed leftover agent container "
                << stopped_created[i].first;
    }
  }

  // 运行中的重复实例：仅在兜底阶段停掉（正常交接旧 agent 回复后自杀，
  // 不会走到这里）；停下的容器保留作回滚点
  if (stop_running_duplicates) {
    for (const auto &name : running_names) {
      SimpleContainerResult stop_result;
      DockerClient::GetInstance(docker_host).StopContainer(name, stop_result);
      if (stop_result.code == crow::status::NO_CONTENT ||
          stop_result.code == crow::status::NOT_MODIFIED) {
        LOG(INFO) << "Groom stopped duplicate agent container " << name;
      } else {
        LOG(WARNING) << "Groom failed to stop duplicate agent container "
                     << name << ": " << stop_result.message;
      }
    }
  }
}

void SelfTerminateAfterUpdate(const std::string &docker_host,
                              const std::string &self_container_name) {
  // Handle() 在 handler 返回后才会 Reply；留出时间让 QoS1 响应送达
  std::this_thread::sleep_for(kReplyFlushDelay);

  SimpleContainerResult policy_result;
  DockerClient::GetInstance(docker_host)
      .UpdateRestartPolicy(self_container_name, "no", policy_result);
  if (policy_result.code != crow::status::OK) {
    LOG(WARNING) << "Failed to update self restart policy (code "
                 << policy_result.code << "), exiting anyway";
  }
  LOG(INFO) << "Agent self-replace complete, exiting";
  std::exit(0);
}

}  // namespace greenseer
