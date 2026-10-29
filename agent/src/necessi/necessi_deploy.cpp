#include "necessi_deploy.hpp"

#include <crow/common.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "agent_config.hpp"
#include "container_mqtt.pb.h"
#include "db/workstation_dao.hpp"
#include "docker/container_request_builder.hpp"
#include "docker/container_util.hpp"
#include "docker/docker_client.hpp"
#include "necessi_container_name.hpp"
#include "necessi_util.hpp"
#include "server_util.pb.h"
#include "validation/version_util.hpp"

namespace greenseer {

namespace {

constexpr std::string_view kNecessiHostPath = "/data/necessi";
constexpr std::string_view kNecessiContainerPath = "/workspaces/necessi";
constexpr int32_t kNecessiMemoryMb = 10240;
constexpr int32_t kNecessiShmSizeMb = 1024;
constexpr std::string_view kNecessiRestartPolicy = "unless-stopped";

NecessiDeployOutcome Fail(std::string message) {
  NecessiDeployOutcome outcome;
  outcome.status = NecessiDeployOutcome::Status::kFailed;
  outcome.message = std::move(message);
  return outcome;
}

}  // namespace

NecessiDeployOutcome DeployWorkstationNecessi(const AgentConfig &config,
                                              WorkstationDao &workstation_dao,
                                              const std::string &workstation_id,
                                              const std::string &version,
                                              ServerType server_type) {
  if (workstation_id.empty()) {
    return Fail("工位 ID 为空");
  }

  std::string resolved_version = version.empty() ? "latest" : version;
  if (!IsStringMatchVersionPattern(resolved_version)) {
    return Fail("版本号格式无效");
  }

  std::string workstation_name;
  std::vector<std::string> envs;
  if (!workstation_dao.Get(workstation_id, workstation_name, envs)) {
    return Fail("工位不存在");
  }

  std::string previous_version;
  const auto containers =
      ListNecessiContainers(config.necessi_container_prefix);
  if (containers.has_value()) {
    for (const auto &container : *containers) {
      if (!IsNecessiContainerForWorkstation(container.name,
                                            config.necessi_container_prefix,
                                            workstation_name)) {
        continue;
      }
      if (IsRunningLike(container.status)) {
        NecessiDeployOutcome outcome;
        outcome.status = NecessiDeployOutcome::Status::kAlreadyRunning;
        outcome.message = "容器已在运行";
        return outcome;
      }
      previous_version = ExtractVersionFromContainerName(
          container.name, config.necessi_container_prefix);
      if (version.empty() && !previous_version.empty()) {
        resolved_version = previous_version;
      }
      auto &docker = DockerClient::GetInstance(config.docker_host);
      if (!IsStoppedLike(container.status)) {
        SimpleContainerResult stop_result;
        docker.StopContainer(container.name, stop_result);
      }
      SimpleContainerResult remove_result;
      docker.RemoveContainer(container.name, remove_result);
      if (remove_result.code != crow::status::NO_CONTENT) {
        return Fail(remove_result.message.empty()
                        ? "删除旧容器失败"
                        : "删除旧容器失败：" + remove_result.message);
      }
      break;
    }
  }

  const std::string container_name = config.necessi_container_prefix +
                                     workstation_name + "_" + resolved_version;

  CreateContainerMqttRequest create_request;
  create_request.set_name(container_name);
  create_request.set_image(std::string(NecessiImagePrefix(server_type)) + ":" +
                           resolved_version);
  create_request.set_network(NETWORK_MODE_HOST);
  create_request.set_gpus("all");
  create_request.set_restart(std::string(kNecessiRestartPolicy));
  create_request.set_memory(kNecessiMemoryMb);
  create_request.set_shm_size(kNecessiShmSizeMb);
  create_request.add_volumes(
      std::string(kNecessiHostPath) + "/data/" + workstation_name + ":" +
      std::string(kNecessiContainerPath) + "/data/" + workstation_id);
  create_request.add_volumes(
      std::string(kNecessiHostPath) + "/logs/" + workstation_name + ":" +
      std::string(kNecessiContainerPath) + "/logs/" + workstation_id);
  create_request.add_volumes(std::string(kNecessiHostPath) + "/models/:" +
                             std::string(kNecessiContainerPath) + "/models");
  create_request.add_volumes(std::string(kNecessiHostPath) + "/configs/:" +
                             std::string(kNecessiContainerPath) + "/configs");
  for (const auto &env : envs) {
    create_request.add_env(env);
  }
  create_request.add_env("WORKSTATION_ID=" + workstation_id);

  CreateContainerResult create_result;
  DockerClient::GetInstance(config.docker_host)
      .CreateContainer(container_name,
                       BuildCreateContainerConfig(create_request),
                       create_result);
  if (create_result.code != crow::status::CREATED) {
    return Fail(create_result.message.empty()
                    ? "创建容器失败"
                    : "创建容器失败：" + create_result.message);
  }

  SimpleContainerResult start_result;
  DockerClient::GetInstance(config.docker_host)
      .StartContainer(container_name, start_result);
  if (start_result.code != crow::status::NO_CONTENT) {
    return Fail(start_result.message.empty()
                    ? "启动容器失败"
                    : "启动容器失败：" + start_result.message);
  }

  NecessiDeployOutcome outcome;
  outcome.status = NecessiDeployOutcome::Status::kOk;
  outcome.message = "部署成功";
  outcome.container_id = create_result.container_id;
  outcome.previous_version = previous_version;
  outcome.deployed_version = resolved_version;
  return outcome;
}

}  // namespace greenseer
