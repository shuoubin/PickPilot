#include "command_handler.hpp"

#include <absl/log/log.h>
#include <crow/common.h>
#include <google/protobuf/repeated_ptr_field.h>

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <ios>
#include <mutex>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "agent_config.hpp"
#include "container_mqtt.pb.h"
#include "db/workstation_dao.hpp"
#include "docker/container_request_builder.hpp"
#include "docker/container_util.hpp"
#include "docker/docker_client.hpp"
#include "keepalived_config.hpp"
#include "mongocxx/pool-fwd.hpp"
#include "mqtt/mqtt_publisher.hpp"
#include "mqtt/result_code.hpp"
#include "necessi_container_name.hpp"
#include "necessi_util.hpp"
#include "server_mqtt.pb.h"
#include "server_util.pb.h"
#include "threading/timer_thread.hpp"
#include "util.pb.h"
#include "validation/version_util.hpp"
#include "vip/vip_state.hpp"
#include "workstation_mqtt.pb.h"
#include "workstation_param_util.hpp"

namespace greenseer {

namespace {

// UpdateVipConfig 的失败阶段码（backend 只区分可接受 {0,206} 与失败）
constexpr int32_t kErrorRenderConf = 1;
constexpr int32_t kErrorWriteConf = 2;
constexpr int32_t kErrorRestartKeepalived = 3;

// update_necessi 的部署参数模板
constexpr std::string_view kNecessiHostPath = "/data/necessi";
constexpr std::string_view kNecessiContainerPath = "/workspaces/necessi";
constexpr int32_t kNecessiMemoryMb = 10240;
constexpr int32_t kNecessiShmSizeMb = 1024;
constexpr std::string_view kNecessiRestartPolicy = "unless-stopped";

bool HasActiveVipConfig(
    const google::protobuf::RepeatedPtrField<VipConfig> &configs) {
  return std::any_of(configs.begin(), configs.end(),
                     [](const VipConfig &config) {
                       return config.role() != VIP_ROLE_UNSPECIFIED;
                     });
}

// 原子写（.tmp + rename），keepalived 依赖 inotify 重载
bool WriteKeepalivedConfig(const std::filesystem::path &path,
                           const std::string &content) {
  const std::filesystem::path tmp_path = path.string() + ".tmp";
  {
    std::ofstream output(tmp_path, std::ios::trunc);
    if (!output) {
      LOG(ERROR) << "Failed to write keepalived config: " << tmp_path;
      return false;
    }
    output << content;
  }

  std::error_code rename_error;
  std::filesystem::rename(tmp_path, path, rename_error);
  if (rename_error) {
    LOG(ERROR) << "Failed to rename keepalived config from " << tmp_path
               << " to " << path << ": " << rename_error.message();
    std::filesystem::remove(tmp_path, rename_error);
    return false;
  }
  return true;
}

bool WriteSleepingMarker(const std::string &path) {
  // 父目录可能不存在（如 /data/greenseer 未挂载卷），先创建再写
  std::error_code error;
  std::filesystem::create_directories(std::filesystem::path(path).parent_path(),
                                      error);
  std::ofstream output(path, std::ios::trunc);
  if (!output) {
    LOG(ERROR) << "Failed to write sleeping marker: " << path;
    return false;
  }
  output << "1";
  return true;
}

bool RemoveSleepingMarker(const std::string &path) {
  if (path.empty()) {
    return true;
  }
  if (std::remove(path.c_str()) != 0 && errno != ENOENT) {
    LOG(ERROR) << "Failed to remove sleeping marker: " << path;
    return false;
  }
  return true;
}

// 休眠/唤醒的公共结果：有部分失败 → 206 + 错误明细；否则 0 + 成功文案
void SetPartialResult(DefaultResponse *result, const std::string &error_message,
                      const char *success_message) {
  if (!error_message.empty()) {
    result->set_status_code(net::mqtt::kCommandPartialSuccess);
    result->set_message(error_message);
  } else {
    result->set_status_code(net::mqtt::kCommandOk);
    result->set_message(success_message);
  }
}

// 校验容器命令的 container_id；非法时填充 400 并返回 false
bool ValidateContainerId(const std::string &container_id,
                         DefaultResponse *result, const char *fail_prefix) {
  if (container_id.empty()) {
    result->set_status_code(crow::status::BAD_REQUEST);
    result->set_message(std::string(fail_prefix) + "：容器ID为空");
    return false;
  }
  return true;
}

}  // namespace

CommandHandler::CommandHandler(AgentConfig config, MqttPublisher *publisher,
                               TimerThread *status_timer,
                               mongocxx::pool &db_pool)
    : config_(std::move(config)),
      publisher_(publisher),
      status_timer_(status_timer),
      workstation_dao_(db_pool) {
  worker_ = std::thread([this] { WorkerLoop(); });
}

CommandHandler::~CommandHandler() {
  {
    const std::lock_guard lock(queue_mutex_);
    exit_ = true;
  }
  cv_.notify_all();
  if (worker_.joinable()) {
    worker_.join();
  }
}

void CommandHandler::Enqueue(ServerMqttRequest request,
                             std::string response_topic) {
  {
    const std::lock_guard lock(queue_mutex_);
    if (exit_) {
      return;
    }
    queue_.push(CommandTask{std::move(request), std::move(response_topic)});
  }
  cv_.notify_one();
}

void CommandHandler::WorkerLoop() {
  std::unique_lock lock(queue_mutex_);
  while (true) {
    cv_.wait(lock, [this] { return exit_ || !queue_.empty(); });
    if (exit_) {
      return;
    }
    auto task = std::move(queue_.front());
    queue_.pop();
    lock.unlock();

    Handle(task);

    lock.lock();
  }
}

void CommandHandler::Reply(const ServerMqttRequest &request,
                           const std::string &response_topic,
                           ServerMqttResponse &response) {
  *response.mutable_header() = request.header();
  publisher_->PublishCommandResponse(response_topic, response);
}

void CommandHandler::Handle(const CommandTask &task) {
  const ServerMqttRequest &request = task.request;
  ServerMqttResponse response;
  switch (request.payload_case()) {
    case ServerMqttRequest::kListNecessiVersion:
      HandleListNecessiVersion(request, response);
      break;
    case ServerMqttRequest::kPullNecessiVersion:
      HandlePullNecessiVersion(request, response);
      break;
    case ServerMqttRequest::kUpdateVipConfig:
      HandleUpdateVipConfig(request, response);
      break;
    case ServerMqttRequest::kServerSleep:
      HandleServerSleep(request, response);
      break;
    case ServerMqttRequest::kServerWake:
      HandleServerWake(request, response);
      break;
    case ServerMqttRequest::kCreateContainerMqtt:
      HandleCreateContainer(request, response);
      break;
    case ServerMqttRequest::kStartContainerMqtt:
      HandleStartContainer(request, response);
      break;
    case ServerMqttRequest::kStopContainerMqtt:
      HandleStopContainer(request, response);
      break;
    case ServerMqttRequest::kRestartContainerMqtt:
      HandleRestartContainer(request, response);
      break;
    case ServerMqttRequest::kRemoveContainerMqtt:
      HandleRemoveContainer(request, response);
      break;
    case ServerMqttRequest::kCreateWorkstationMqtt:
      HandleCreateWorkstation(request, response);
      break;
    case ServerMqttRequest::kDeleteWorkstationMqtt:
      HandleDeleteWorkstation(request, response);
      break;
    case ServerMqttRequest::kUpdateNecessi:
      HandleUpdateNecessi(request, response);
      break;
    default:
      LOG(WARNING) << "Unknown command payload_case: "
                   << request.payload_case();
      return;
  }
  Reply(request, task.response_topic, response);
}

void CommandHandler::HandleListNecessiVersion(
    const ServerMqttRequest & /*request*/, ServerMqttResponse &response) const {
  auto *result = response.mutable_list_necessi_version();
  ListImageResult list_result;
  DockerClient::GetInstance(config_.docker_host)
      .ListImage(std::string(kNecessiJihuPrefix), list_result);
  auto *http_response = result->mutable_http_response();
  if (list_result.code != crow::status::OK) {
    http_response->set_status_code(list_result.code);
    http_response->set_message("获取镜像列表失败");
    return;
  }
  for (const auto &tag : list_result.tags) {
    std::string version = tag.size() > kNecessiJihuPrefix.size() + 1
                              ? tag.substr(kNecessiJihuPrefix.size() + 1)
                              : std::string{};
    if (IsStringMatchVersionPattern(version)) {
      result->add_version(std::move(version));
    }
  }
  http_response->set_status_code(crow::status::OK);
}

void CommandHandler::HandlePullNecessiVersion(
    const ServerMqttRequest &request, ServerMqttResponse &response) const {
  const auto &pull_request = request.pull_necessi_version();
  CreateImageResult create_result;
  DockerClient::GetInstance(config_.docker_host)
      .CreateImage(std::string(kNecessiJihuPrefix), pull_request.version(),
                   pull_request.auth_json(), create_result);

  auto *result = response.mutable_pull_necessi_version();
  result->set_status_code(create_result.code);
  if (create_result.code != crow::status::OK) {
    result->set_message("拉取镜像失败");
  }
}

void CommandHandler::HandleUpdateVipConfig(const ServerMqttRequest &request,
                                           ServerMqttResponse &response) {
  auto *result = response.mutable_update_vip_config();
  const auto &configs = request.update_vip_config().vip_configs();

  if (!HasActiveVipConfig(configs)) {
    if (!ClearVipStateDir(config_.vip_state_dir)) {
      LOG(WARNING)
          << "Failed to clear VIP state dir before stopping keepalived";
    }
    if (!config_.keepalived_container_name.empty()) {
      StopContainerByName(config_.keepalived_container_name);
    }
    result->set_status_code(net::mqtt::kCommandOk);
    result->set_message("VIP配置已清除，keepalived已停止");
    status_timer_->Wake();
    return;
  }

  const std::string conf = RenderKeepalivedConf(configs);
  if (conf.empty()) {
    result->set_status_code(kErrorRenderConf);
    result->set_message("生成keepalived.conf失败");
    return;
  }
  if (!WriteKeepalivedConfig(config_.keepalived_config_path, conf)) {
    result->set_status_code(kErrorWriteConf);
    result->set_message("写入keepalived.conf失败");
    return;
  }
  if (config_.keepalived_container_name.empty()) {
    result->set_status_code(kErrorWriteConf);
    result->set_message("未配置keepalived容器名称");
    return;
  }

  if (!ClearVipStateDir(config_.vip_state_dir)) {
    LOG(WARNING)
        << "Failed to clear VIP state dir before applying keepalived config";
  }

  if (!RestartContainerByName(config_.keepalived_container_name)) {
    if (!StartContainerByName(config_.keepalived_container_name)) {
      result->set_status_code(kErrorRestartKeepalived);
      result->set_message("重启keepalived容器失败");
      return;
    }
  }

  result->set_status_code(net::mqtt::kCommandOk);
  result->set_message("VIP配置已应用，keepalived已重启");
  status_timer_->Wake();
}

void CommandHandler::HandleServerSleep(const ServerMqttRequest & /*request*/,
                                       ServerMqttResponse &response) {
  auto *result = response.mutable_server_sleep();
  std::string error_message;

  const auto containers =
      ListNecessiContainers(config_.necessi_container_prefix);
  if (!containers.has_value()) {
    result->set_status_code(crow::status::INTERNAL_SERVER_ERROR);
    result->set_message("枚举容器失败");
    return;
  }

  for (const auto &name : CollectNecessiNames(*containers, IsRunningLike)) {
    if (!StopContainerByName(name)) {
      error_message += "停止容器失败：" + name + "；";
    }
  }

  if (!config_.keepalived_container_name.empty()) {
    if (!StopContainerByName(config_.keepalived_container_name)) {
      error_message += "停止keepalived失败; ";
    }
  }

  ClearVipStateDir(config_.vip_state_dir);
  WriteSleepingMarker(config_.host_sleeping_marker_path);
  status_timer_->Wake();

  SetPartialResult(result, error_message, "休眠成功");
}

void CommandHandler::HandleServerWake(const ServerMqttRequest & /*request*/,
                                      ServerMqttResponse &response) {
  auto *result = response.mutable_server_wake();
  std::string error_message;

  // 先重启 keepalived，VIP 重新获取后再启动工位容器
  if (!config_.keepalived_container_name.empty()) {
    if (!RestartContainerByName(config_.keepalived_container_name)) {
      error_message += "重启keepalived失败; ";
    }
  }

  const auto containers =
      ListNecessiContainers(config_.necessi_container_prefix);
  if (!containers.has_value()) {
    result->set_status_code(crow::status::INTERNAL_SERVER_ERROR);
    result->set_message("枚举容器失败");
    return;
  }

  for (const auto &name : CollectNecessiNames(*containers, IsStoppedLike)) {
    if (!StartContainerByName(name)) {
      error_message += "重启容器失败：" + name + "；";
    }
  }

  RemoveSleepingMarker(config_.host_sleeping_marker_path);
  status_timer_->Wake();

  SetPartialResult(result, error_message, "唤醒成功");
}

void CommandHandler::HandleCreateContainer(const ServerMqttRequest &request,
                                           ServerMqttResponse &response) const {
  auto *result = response.mutable_create_container_mqtt();
  auto *http_response = result->mutable_http_response();
  const auto &create_request = request.create_container_mqtt();
  if (create_request.image().empty()) {
    http_response->set_status_code(crow::status::BAD_REQUEST);
    http_response->set_message("创建容器失败：镜像为空");
    return;
  }

  const std::string config_json = BuildCreateContainerConfig(create_request);
  CreateContainerResult create_result;
  DockerClient::GetInstance(config_.docker_host)
      .CreateContainer(create_request.name(), config_json, create_result);

  http_response->set_status_code(create_result.code);
  if (create_result.code == crow::status::CREATED) {
    result->set_container_id(create_result.container_id);
    http_response->set_message("创建容器成功：" + create_result.container_id);
  } else {
    http_response->set_message(create_result.message.empty()
                                   ? "创建容器失败"
                                   : "创建容器失败：" + create_result.message);
  }
}

void CommandHandler::HandleStartContainer(const ServerMqttRequest &request,
                                          ServerMqttResponse &response) const {
  auto *result = response.mutable_start_container_mqtt();
  const auto &container_request = request.start_container_mqtt();
  if (!ValidateContainerId(container_request.container_id(), result,
                           "启动容器失败")) {
    return;
  }

  SimpleContainerResult docker_result;
  DockerClient::GetInstance(config_.docker_host)
      .StartContainer(container_request.container_id(), docker_result);

  result->set_status_code(docker_result.code);
  if (docker_result.code == crow::status::NO_CONTENT ||
      docker_result.code == crow::status::NOT_MODIFIED) {  // 304 = 已在运行
    result->set_message("容器启动成功");
  } else {
    result->set_message(docker_result.message.empty()
                            ? "启动容器失败"
                            : "启动容器失败：" + docker_result.message);
  }
}

void CommandHandler::HandleStopContainer(const ServerMqttRequest &request,
                                         ServerMqttResponse &response) const {
  auto *result = response.mutable_stop_container_mqtt();
  const auto &container_request = request.stop_container_mqtt();
  if (!ValidateContainerId(container_request.container_id(), result,
                           "停止容器失败")) {
    return;
  }

  SimpleContainerResult docker_result;
  DockerClient::GetInstance(config_.docker_host)
      .StopContainer(container_request.container_id(), docker_result);

  result->set_status_code(docker_result.code);
  if (docker_result.code == crow::status::NO_CONTENT ||
      docker_result.code == crow::status::NOT_MODIFIED) {  // 304 = 已停止
    result->set_message("容器停止成功");
  } else {
    result->set_message(docker_result.message.empty()
                            ? "停止容器失败"
                            : "停止容器失败：" + docker_result.message);
  }
}

void CommandHandler::HandleRestartContainer(
    const ServerMqttRequest &request, ServerMqttResponse &response) const {
  auto *result = response.mutable_restart_container_mqtt();
  const auto &container_request = request.restart_container_mqtt();
  if (!ValidateContainerId(container_request.container_id(), result,
                           "重启容器失败")) {
    return;
  }

  SimpleContainerResult docker_result;
  DockerClient::GetInstance(config_.docker_host)
      .RestartContainer(container_request.container_id(), docker_result);

  result->set_status_code(docker_result.code);
  if (docker_result.code == crow::status::NO_CONTENT) {
    result->set_message("容器重启成功");
  } else {
    result->set_message(docker_result.message.empty()
                            ? "重启容器失败"
                            : "重启容器失败：" + docker_result.message);
  }
}

void CommandHandler::HandleRemoveContainer(const ServerMqttRequest &request,
                                           ServerMqttResponse &response) const {
  auto *result = response.mutable_remove_container_mqtt();
  const auto &container_request = request.remove_container_mqtt();
  if (!ValidateContainerId(container_request.container_id(), result,
                           "删除容器失败")) {
    return;
  }

  SimpleContainerResult docker_result;
  DockerClient::GetInstance(config_.docker_host)
      .RemoveContainer(container_request.container_id(), docker_result);

  result->set_status_code(docker_result.code);
  if (docker_result.code == crow::status::NO_CONTENT) {
    result->set_message("容器删除成功");
  } else {
    result->set_message(docker_result.message.empty()
                            ? "删除容器失败"
                            : "删除容器失败：" + docker_result.message);
  }
}

void CommandHandler::HandleCreateWorkstation(const ServerMqttRequest &request,
                                             ServerMqttResponse &response) {
  auto *result = response.mutable_create_workstation_mqtt();
  auto *http_response = result->mutable_http_response();
  const auto &create_request = request.create_workstation_mqtt();

  // 工位数据库操作在 agent 本地库执行，agent-mongodb-sync 同步上云
  std::string workstation_id;
  if (!workstation_dao_.Create(create_request, workstation_id)) {
    http_response->set_status_code(crow::status::BAD_REQUEST);
    http_response->set_message("插入新工位失败");
    return;
  }

  // 初始化工位参数：config_json 优先，失败回退默认文件；非致命
  std::vector<WorkstationParameter> parameters;
  bool loaded = false;
  if (create_request.has_config_json() &&
      !create_request.config_json().empty()) {
    loaded = ParseWorkstationParametersFromJson(create_request.config_json(),
                                                parameters);
    if (!loaded) {
      LOG(ERROR) << "Failed to parse uploaded workstation parameter config: "
                 << workstation_id;
    }
  }
  if (!loaded && !LoadDefaultWorkstationParameters(parameters)) {
    LOG(ERROR) << "Failed to load workstation parameter config: "
               << workstation_id;
  }
  AssembleWorkstationParameters(parameters, create_request);
  if (!workstation_dao_.UpsertParameters(workstation_id, parameters)) {
    LOG(ERROR) << "Failed to initialize workstation parameters: "
               << workstation_id;
  }

  result->set_workstation_id(workstation_id);
  http_response->set_status_code(crow::status::CREATED);
  http_response->set_message("创建工位成功");
}

void CommandHandler::HandleDeleteWorkstation(const ServerMqttRequest &request,
                                             ServerMqttResponse &response) {
  auto *result = response.mutable_delete_workstation_mqtt();
  const auto &delete_request = request.delete_workstation_mqtt();
  const std::string &workstation_id = delete_request.workstation_id();

  if (workstation_id.empty()) {
    result->set_status_code(crow::status::BAD_REQUEST);
    result->set_message("删除工位失败：工位ID为空");
    return;
  }

  // 工位下有 necessi 容器时不允许删除（容器名 necessi_<工位名>_<版本>）
  std::string workstation_name;
  if (workstation_dao_.GetName(workstation_id, workstation_name)) {
    const auto containers =
        ListNecessiContainers(config_.necessi_container_prefix);
    if (containers.has_value()) {
      for (const auto &[name, state] : *containers) {
        if (IsNecessiContainerForWorkstation(
                name, config_.necessi_container_prefix, workstation_name)) {
          result->set_status_code(crow::status::CONFLICT);
          result->set_message("工位下有容器，不允许删除");
          return;
        }
      }
    }
  }

  if (!workstation_dao_.Delete(workstation_id)) {
    result->set_status_code(crow::status::BAD_REQUEST);
    result->set_message("MongoDB删除失败");
    return;
  }
  if (!workstation_dao_.DeleteParameters(workstation_id)) {
    LOG(ERROR) << "Failed to delete workstation parameters: " << workstation_id;
  }
  result->set_status_code(crow::status::NO_CONTENT);
  result->set_message("删除工位成功");
}

void CommandHandler::HandleUpdateNecessi(const ServerMqttRequest &request,
                                         ServerMqttResponse &response) {
  auto *result = response.mutable_update_necessi();
  auto *http_response = result->mutable_http_response();
  const auto &update_request = request.update_necessi();

  if (update_request.workstation_id().empty()) {
    http_response->set_status_code(crow::status::BAD_REQUEST);
    http_response->set_message("更新失败：工位ID为空");
    return;
  }
  const std::string version =
      update_request.version().empty() ? "latest" : update_request.version();
  if (!IsStringMatchVersionPattern(version)) {
    http_response->set_status_code(crow::status::BAD_REQUEST);
    http_response->set_message("更新失败：版本号格式无效");
    return;
  }

  std::string workstation_name;
  std::vector<std::string> envs;
  if (!workstation_dao_.Get(update_request.workstation_id(), workstation_name,
                            envs)) {
    http_response->set_status_code(crow::status::NOT_FOUND);
    http_response->set_message("更新失败：工位不存在");
    return;
  }

  // 找该工位当前容器（记旧版本）；有则先停再删
  std::string previous_version;
  const auto containers =
      ListNecessiContainers(config_.necessi_container_prefix);
  if (containers.has_value()) {
    for (const auto &[name, state] : *containers) {
      if (!IsNecessiContainerForWorkstation(
              name, config_.necessi_container_prefix, workstation_name)) {
        continue;
      }
      previous_version = ExtractVersionFromContainerName(
          name, config_.necessi_container_prefix);
      auto &docker = DockerClient::GetInstance(config_.docker_host);
      if (!IsStoppedLike(state)) {
        SimpleContainerResult stop_result;
        docker.StopContainer(name, stop_result);
      }
      SimpleContainerResult remove_result;
      docker.RemoveContainer(name, remove_result);
      if (remove_result.code != crow::status::NO_CONTENT) {
        http_response->set_status_code(remove_result.code);
        http_response->set_message(remove_result.message.empty()
                                       ? "更新失败：删除旧容器失败"
                                       : "更新失败：删除旧容器失败：" +
                                             remove_result.message);
        return;
      }
      break;
    }
  }

  const std::string container_name =
      std::string(config_.necessi_container_prefix) + workstation_name + "_" +
      version;

  // 部署参数模板与旧版 UpdateNecessiHandler 保持一致
  CreateContainerMqttRequest create_request;
  create_request.set_name(container_name);
  create_request.set_image(std::string(kNecessiJihuPrefix) + ":" + version);
  create_request.set_network(NETWORK_MODE_HOST);
  create_request.set_gpus("all");
  create_request.set_restart(std::string(kNecessiRestartPolicy));
  create_request.set_memory(kNecessiMemoryMb);
  create_request.set_shm_size(kNecessiShmSizeMb);
  create_request.add_volumes(std::string(kNecessiHostPath) + "/data/" +
                             workstation_name + ":" +
                             std::string(kNecessiContainerPath) + "/data/" +
                             update_request.workstation_id());
  create_request.add_volumes(std::string(kNecessiHostPath) + "/logs/" +
                             workstation_name + ":" +
                             std::string(kNecessiContainerPath) + "/logs/" +
                             update_request.workstation_id());
  create_request.add_volumes(std::string(kNecessiHostPath) + "/models/:" +
                             std::string(kNecessiContainerPath) + "/models");
  create_request.add_volumes(std::string(kNecessiHostPath) + "/configs/:" +
                             std::string(kNecessiContainerPath) + "/configs");
  for (const auto &env : envs) {
    create_request.add_env(env);
  }
  create_request.add_env("WORKSTATION_ID=" + update_request.workstation_id());

  CreateContainerResult create_result;
  DockerClient::GetInstance(config_.docker_host)
      .CreateContainer(container_name,
                       BuildCreateContainerConfig(create_request),
                       create_result);
  if (create_result.code != crow::status::CREATED) {
    http_response->set_status_code(create_result.code);
    http_response->set_message(create_result.message.empty()
                                   ? "更新失败：创建容器失败"
                                   : "更新失败：创建容器失败：" +
                                         create_result.message);
    return;
  }

  SimpleContainerResult start_result;
  DockerClient::GetInstance(config_.docker_host)
      .StartContainer(container_name, start_result);
  if (start_result.code != crow::status::NO_CONTENT) {
    http_response->set_status_code(start_result.code);
    http_response->set_message(start_result.message.empty()
                                   ? "更新失败：启动容器失败"
                                   : "更新失败：启动容器失败：" +
                                         start_result.message);
    return;
  }

  result->set_container_id(create_result.container_id);
  result->set_previous_version(previous_version);
  http_response->set_status_code(crow::status::OK);
  http_response->set_message("更新成功");
}

}  // namespace greenseer
