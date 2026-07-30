#include <algorithm>
#include <filesystem>
#include <fstream>

#include "absl/log/log.h"
#include "docker_container_util.hpp"
#include "keepalived_config.hpp"
#include "tunnel_client.hpp"
#include "vip_state.hpp"

namespace greenseer {

namespace {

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

bool HasActiveVipConfig(
    const google::protobuf::RepeatedPtrField<VipConfig> &configs) {
  return std::any_of(configs.begin(), configs.end(),
                     [](const VipConfig &config) {
                       return config.role() != VIP_ROLE_UNSPECIFIED;
                     });
}

}  // namespace

void TunnelClient::DeployVipConfig(ServerMessage &msg) {
  ClientMessage reply;
  reply.set_id(msg.id());
  auto &result = *reply.mutable_deploy_vip_config();
  const auto &configs = msg.deploy_vip_config().vip_configs();

  const auto finalize_deploy = [this]() {
    InvalidateVipStateCache();
    SendHeartbeat(ClientMessage::kHealthCheck);
    RequestFollowUpHealthCheck(3);
  };

  if (!HasActiveVipConfig(configs)) {
    if (!ClearVipStateDir(options_->vip_state_dir)) {
      LOG(WARNING)
          << "Failed to clear VIP state dir before stopping keepalived";
    }
    if (!options_->keepalived_container_name.empty()) {
      StopContainerByName(options_->keepalived_container_name);
    }
    result.set_code(0);
    result.set_message("VIP 配置已清除，keepalived 已停止");
    Send(reply);
    finalize_deploy();
    return;
  }

  const std::string conf = RenderKeepalivedConf(configs);
  if (conf.empty()) {
    result.set_code(1);
    result.set_message("生成 keepalived.conf 失败");
    Send(reply);
    return;
  }
  if (!WriteKeepalivedConfig(options_->keepalived_config_path, conf)) {
    result.set_code(1);
    result.set_message("写入 keepalived.conf 失败");
    Send(reply);
    return;
  }

  if (options_->keepalived_container_name.empty()) {
    result.set_code(2);
    result.set_message("未配置 keepalived 容器名称");
    Send(reply);
    return;
  }

  if (!ClearVipStateDir(options_->vip_state_dir)) {
    LOG(WARNING) << "Failed to clear VIP state dir before applying keepalived "
                    "config";
  }

  if (!RestartContainerByName(options_->keepalived_container_name)) {
    if (!StartContainerByName(options_->keepalived_container_name)) {
      result.set_code(3);
      result.set_message("重启 keepalived 容器失败");
      Send(reply);
      return;
    }
  }

  result.set_code(0);
  result.set_message("VIP 配置已应用，keepalived 已重启");
  Send(reply);
  finalize_deploy();
}

}  // namespace greenseer
