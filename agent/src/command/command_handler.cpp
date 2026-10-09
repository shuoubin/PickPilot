#include "command_handler.hpp"

#include <absl/log/log.h>
#include <crow/common.h>
#include <google/protobuf/repeated_ptr_field.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <ios>
#include <mutex>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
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
#include "update/agent_update.hpp"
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

// agent 自更新的软交接检查参数（新容器启动后的确认轮询）
constexpr int kAgentUpdateVerifyIntervalSeconds = 2;
constexpr int kAgentUpdateVerifyMaxAttempts = 5;
// 连续观察到 RUNNING 的采样次数（防止启动即崩的容器在首个采样点仍处于
// RUNNING 造成误判；间隔 2s 连续两次即要求稳定运行至少 2s）
constexpr int kAgentUpdateVerifyMinRunningChecks = 2;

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
    case ServerMqttRequest::kUpdateAgent:
      HandleUpdateAgent(request, response);
      break;
    case ServerMqttRequest::kGetAgentConfig:
      HandleGetAgentConfig(request, response);
      break;
    case ServerMqttRequest::kListAgentVersions:
      HandleListAgentVersions(request, response);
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
    const ServerMqttRequest &request, ServerMqttResponse &response) const {
  auto *result = response.mutable_list_necessi_version();
  const std::string_view prefix =
      NecessiImagePrefix(request.list_necessi_version().server_type());
  ListImageResult list_result;
  DockerClient::GetInstance(config_.docker_host)
      .ListImage(std::string(prefix), list_result);
  auto *http_response = result->mutable_http_response();
  if (list_result.code != crow::status::OK) {
    http_response->set_status_code(list_result.code);
    http_response->set_message("获取镜像列表失败");
    return;
  }
  for (const auto &tag : list_result.tags) {
    std::string version = tag.size() > prefix.size() + 1
                              ? tag.substr(prefix.size() + 1)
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
      .CreateImage(std::string(NecessiImagePrefix(pull_request.server_type())),
                   pull_request.version(), pull_request.auth_json(),
                   create_result);

  auto *result = response.mutable_pull_necessi_version();
  result->set_status_code(create_result.code);
  if (create_result.code != crow::status::OK) {
    result->set_message("拉取镜像失败");
  }
}

void CommandHandler::HandleUpdateAgent(const ServerMqttRequest &request,
                                       ServerMqttResponse &response) const {
  auto *result = response.mutable_update_agent();
  auto *http_response = result->mutable_http_response();
  const auto &update_request = request.update_agent();

  if (!IsStringMatchVersionPattern(update_request.version())) {
    http_response->set_status_code(crow::status::BAD_REQUEST);
    http_response->set_message("更新失败：版本号格式无效");
    return;
  }
  // GREENSSER_VERSION 为编译期版本号宏；trunk 在无 compile_commands.json 时
  // 合成的编译命令（或空版本构建）会把它展开为空串，触发 size-empty 误报。
  // 此处语义是与当前版本比较，不可替换为 empty()
  // NOLINTNEXTLINE(readability-container-size-empty)
  if (update_request.version() == GREENSSER_VERSION) {
    http_response->set_status_code(crow::status::BAD_REQUEST);
    http_response->set_message("更新失败：已在该版本");
    return;
  }

  // 1. 镜像获取：按来源决策。本地来源只认本机已有镜像（预置/离线部署），
  //    缺失即报错不拉取；远程来源只从 registry 拉取，失败即报错不降级。
  //    两种失败均不触碰运行态
  const std::string local_tag =
      std::string(kAgentImagePrefix) + ":" + update_request.version();
  if (update_request.use_local_image()) {
    ListImageResult list_result;
    DockerClient::GetInstance(config_.docker_host)
        .ListImage(local_tag, list_result);
    if (list_result.code != crow::status::OK || list_result.tags.empty()) {
      http_response->set_status_code(crow::status::BAD_REQUEST);
      http_response->set_message("更新失败：本地镜像不存在：" + local_tag);
      return;
    }
    LOG(INFO) << "Using local image: " << local_tag;
  } else {
    CreateImageResult create_image_result;
    DockerClient::GetInstance(config_.docker_host)
        .CreateImage(std::string(kAgentImagePrefix), update_request.version(),
                     update_request.auth_json(), create_image_result);
    if (create_image_result.code != crow::status::OK) {
      http_response->set_status_code(create_image_result.code);
      http_response->set_message(create_image_result.message.empty()
                                     ? "更新失败：拉取镜像失败"
                                     : "更新失败：" +
                                           create_image_result.message);
      return;
    }
  }

  // 2. 解析自身容器（版本化名优先，无版本号旧名回退）并克隆配置，仅替换
  //    镜像、按 overrides 覆盖启动参数（新容器名带版本号，不与旧容器冲突）
  const std::string self_name = ResolveSelfAgentContainerName(
      config_.docker_host, config_.agent_container_prefix);
  if (self_name.empty()) {
    http_response->set_status_code(crow::status::INTERNAL_SERVER_ERROR);
    http_response->set_message(
        "更新失败：未找到自身容器（裸二进制运行不支持自更新）");
    return;
  }
  ContainerConfigResult inspect_result;
  DockerClient::GetInstance(config_.docker_host)
      .InspectContainerConfig(self_name, inspect_result);
  if (inspect_result.code != crow::status::OK) {
    http_response->set_status_code(inspect_result.code);
    http_response->set_message("更新失败：获取自身容器配置失败");
    return;
  }
  const std::vector<std::string> env(update_request.env().begin(),
                                     update_request.env().end());
  const std::vector<std::string> entrypoint(update_request.entrypoint().begin(),
                                            update_request.entrypoint().end());
  const std::vector<std::string> volumes(update_request.volumes().begin(),
                                         update_request.volumes().end());
  const std::string new_container_name =
      config_.agent_container_prefix + "-" + update_request.version();
  const std::string create_config = BuildAgentContainerConfigFromInspect(
      inspect_result.config_json,
      std::string(kAgentImagePrefix) + ":" + update_request.version(), env,
      entrypoint, volumes);
  if (create_config.empty()) {
    http_response->set_status_code(crow::status::INTERNAL_SERVER_ERROR);
    http_response->set_message("更新失败：生成新容器配置失败");
    return;
  }

  // 3. 创建并启动新容器。同名旧容器（groom 保留的已停回滚点，或此前
  //    回退到同一版本号的残留）会占名，先删除；运行中的同名容器不删
  //    （create 会以 409 失败并透传错误，不误杀）
  SimpleContainerResult cleanup_result;
  DockerClient::GetInstance(config_.docker_host)
      .RemoveContainer(new_container_name, cleanup_result);
  CreateContainerResult create_result;
  DockerClient::GetInstance(config_.docker_host)
      .CreateContainer(new_container_name, create_config, create_result);
  if (create_result.code != crow::status::CREATED) {
    http_response->set_status_code(create_result.code);
    http_response->set_message(create_result.message.empty()
                                   ? "更新失败：创建新容器失败"
                                   : "更新失败：创建新容器失败：" +
                                         create_result.message);
    return;
  }
  SimpleContainerResult start_result;
  DockerClient::GetInstance(config_.docker_host)
      .StartContainer(new_container_name, start_result);
  if (start_result.code != crow::status::NO_CONTENT &&
      start_result.code != crow::status::NOT_MODIFIED) {
    // 清理现场，旧 agent 继续运行
    SimpleContainerResult remove_result;
    DockerClient::GetInstance(config_.docker_host)
        .RemoveContainer(new_container_name, remove_result);
    http_response->set_status_code(start_result.code);
    http_response->set_message("更新失败：启动新容器失败");
    return;
  }

  // 4. 软交接检查：确认新容器稳定 RUNNING。先等一个采样间隔再开始
  //    （启动即崩的容器会在这段时间退出），且要求连续两次采样均为
  //    RUNNING；反复崩溃（restart 策略下表现为 RESTARTING）视为失败，
  //    停删新容器后旧 agent 继续运行
  int consecutive_running = 0;
  for (int attempt = 0; attempt < kAgentUpdateVerifyMaxAttempts; ++attempt) {
    std::this_thread::sleep_for(
        std::chrono::seconds(kAgentUpdateVerifyIntervalSeconds));
    InspectContainerResult state_result;
    DockerClient::GetInstance(config_.docker_host)
        .InspectContainer(new_container_name, state_result);
    if (state_result.code == crow::status::OK &&
        IsRunningLike(state_result.status)) {
      if (++consecutive_running >= kAgentUpdateVerifyMinRunningChecks) {
        break;
      }
    } else {
      consecutive_running = 0;
    }
  }
  if (consecutive_running < kAgentUpdateVerifyMinRunningChecks) {
    SimpleContainerResult stop_result;
    DockerClient::GetInstance(config_.docker_host)
        .StopContainer(new_container_name, stop_result);
    SimpleContainerResult remove_result;
    DockerClient::GetInstance(config_.docker_host)
        .RemoveContainer(new_container_name, remove_result);
    http_response->set_status_code(crow::status::INTERNAL_SERVER_ERROR);
    http_response->set_message("更新失败：新容器未进入运行状态，已回滚");
    return;
  }

  // 5. 成功：Reply 由 Handle() 统一调用，这里延后到回复入队后再自杀；
  //    旧容器残留由新 agent 启动时的 groom 清理
  result->set_previous_version(GREENSSER_VERSION);
  result->set_new_version(update_request.version());
  http_response->set_status_code(crow::status::OK);
  http_response->set_message("更新成功，正在切换");
  std::thread([docker_host = config_.docker_host, self_name] {
    SelfTerminateAfterUpdate(docker_host, self_name);
  }).detach();
}

void CommandHandler::HandleGetAgentConfig(const ServerMqttRequest & /*request*/,
                                          ServerMqttResponse &response) const {
  auto *result = response.mutable_get_agent_config();
  std::vector<std::string> env;
  std::vector<std::string> entrypoint;
  std::vector<std::string> volumes;
  // 解析失败显式报错：不能把「解析失败」伪装成「配置为空」
  // （静默空值会让前端误以为该服务器没有配置）
  if (!CollectAgentContainerConfig(config_.docker_host,
                                   config_.agent_container_prefix, env,
                                   entrypoint, volumes)) {
    result->mutable_http_response()->set_status_code(crow::status::NOT_FOUND);
    result->mutable_http_response()->set_message(
        "无法定位自身容器，无法获取启动配置");
    return;
  }
  for (auto &item : env) {
    result->add_env(std::move(item));
  }
  for (auto &item : entrypoint) {
    result->add_entrypoint(std::move(item));
  }
  for (auto &item : volumes) {
    result->add_volumes(std::move(item));
  }
  result->mutable_http_response()->set_status_code(crow::status::OK);
}

void CommandHandler::HandleListAgentVersions(
    const ServerMqttRequest & /*request*/, ServerMqttResponse &response) const {
  auto *result = response.mutable_list_agent_versions();
  ListImageResult list_result;
  DockerClient::GetInstance(config_.docker_host)
      .ListImage(std::string(kAgentImagePrefix), list_result);
  auto *http_response = result->mutable_http_response();
  if (list_result.code != crow::status::OK) {
    http_response->set_status_code(list_result.code);
    http_response->set_message("获取本地镜像列表失败");
    return;
  }
  for (const auto &tag : list_result.tags) {
    // RepoTags 形如 <kAgentImagePrefix>:<version>，剥前缀取版本号
    std::string version = tag.size() > kAgentImagePrefix.size() + 1
                              ? tag.substr(kAgentImagePrefix.size() + 1)
                              : std::string{};
    if (IsStringMatchVersionPattern(version)) {
      result->add_version(std::move(version));
    }
  }
  http_response->set_status_code(crow::status::OK);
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
  const auto create_status =
      workstation_dao_.Create(create_request, workstation_id);
  if (create_status == WorkstationDao::CreateStatus::kDuplicateName) {
    http_response->set_status_code(crow::status::BAD_REQUEST);
    http_response->set_message("创建失败：该场地已存在同名工位");
    return;
  }
  if (create_status != WorkstationDao::CreateStatus::kOk) {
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
      for (const auto &container : *containers) {
        if (IsNecessiContainerForWorkstation(container.name,
                                             config_.necessi_container_prefix,
                                             workstation_name)) {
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
    for (const auto &container : *containers) {
      if (!IsNecessiContainerForWorkstation(container.name,
                                            config_.necessi_container_prefix,
                                            workstation_name)) {
        continue;
      }
      previous_version = ExtractVersionFromContainerName(
          container.name, config_.necessi_container_prefix);
      auto &docker = DockerClient::GetInstance(config_.docker_host);
      if (!IsStoppedLike(container.status)) {
        SimpleContainerResult stop_result;
        docker.StopContainer(container.name, stop_result);
      }
      SimpleContainerResult remove_result;
      docker.RemoveContainer(container.name, remove_result);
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
  create_request.set_image(
      std::string(NecessiImagePrefix(update_request.server_type())) + ":" +
      version);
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
