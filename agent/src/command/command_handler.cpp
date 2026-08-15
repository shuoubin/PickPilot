#include "command_handler.hpp"

#include "docker/container_util.hpp"
#include "keepalived_config.hpp"
#include "mqtt/result_code.hpp"
#include "necessi_util.hpp"
#include "validation/version_util.hpp"

namespace greenseer {

namespace {

// UpdateVipConfig 的失败阶段码（backend 只区分可接受 {0,206} 与失败）
constexpr int32_t kErrorRenderConf = 1;
constexpr int32_t kErrorWriteConf = 2;
constexpr int32_t kErrorRestartKeepalived = 3;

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
void SetPartialResult(DefaultResponse *result,
                      const std::string &error_message,
                      const char *success_message) {
  if (!error_message.empty()) {
    result->set_status_code(net::mqtt::kCommandPartialSuccess);
    result->set_message(error_message);
  } else {
    result->set_status_code(net::mqtt::kCommandOk);
    result->set_message(success_message);
  }
}

}  // namespace

CommandHandler::CommandHandler(const AgentConfig &config,
                               MqttPublisher *publisher,
                               CachedVipState *vip_cache,
                               TimerThread *status_timer)
    : config_(config),
      publisher_(publisher),
      vip_cache_(vip_cache),
      status_timer_(status_timer) {
  worker_ = std::thread([this] { WorkerLoop(); });
}

CommandHandler::~CommandHandler() {
  {
    std::lock_guard lock(queue_mutex_);
    exit_ = true;
  }
  cv_.notify_all();
  if (worker_.joinable()) {
    worker_.join();
  }
}

void CommandHandler::Enqueue(ServerMqttRequest request) {
  {
    std::lock_guard lock(queue_mutex_);
    if (exit_) {
      return;
    }
    queue_.push(std::move(request));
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
    auto request = std::move(queue_.front());
    queue_.pop();
    lock.unlock();

    Handle(request);

    lock.lock();
  }
}

void CommandHandler::Reply(const ServerMqttRequest &request,
                           ServerMqttResponse &response) {
  *response.mutable_header() = request.header();
  publisher_->PublishCommandResponse(response);
}

void CommandHandler::Handle(const ServerMqttRequest &request) {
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
    default:
      LOG(WARNING) << "Unknown command payload_case: "
                   << request.payload_case();
      return;
  }
  Reply(request, response);
}

void CommandHandler::HandleListNecessiVersion(
    const ServerMqttRequest & /*request*/, ServerMqttResponse &response) {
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

void CommandHandler::HandlePullNecessiVersion(const ServerMqttRequest &request,
                                              ServerMqttResponse &response) {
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

  const auto finalize_deploy = [this] {
    vip_cache_->Invalidate();
    status_timer_->Wake();
  };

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
    finalize_deploy();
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
  finalize_deploy();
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
  vip_cache_->Invalidate();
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

}  // namespace greenseer
