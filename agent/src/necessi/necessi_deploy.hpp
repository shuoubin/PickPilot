#pragma once

#include <string>

#include "agent_config.hpp"
#include "db/workstation_dao.hpp"
#include "server_util.pb.h"

namespace greenseer {

struct NecessiDeployOutcome {
  enum class Status {
    kOk,
    kAlreadyRunning,  // 工位容器已在运行，无需重建
    kFailed,
  };

  Status status = Status::kFailed;
  std::string message;
  std::string container_id;
  std::string previous_version;
  std::string deployed_version;  // 本次实际部署的版本（kOk 时有效）
};

// 为工位部署 necessi 容器（停删旧容器、创建并启动新容器）。version 为空时
// 优先沿用本机已有容器名中的版本，否则使用 latest。server_type
// 决定镜像仓库前缀。
NecessiDeployOutcome DeployWorkstationNecessi(const AgentConfig &config,
                                              WorkstationDao &workstation_dao,
                                              const std::string &workstation_id,
                                              const std::string &version,
                                              ServerType server_type);

}  // namespace greenseer
