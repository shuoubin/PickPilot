#pragma once

#include <string>
#include <vector>

#include "server_util.pb.h"

namespace greenseer {

// Jihulab 容器镜像仓库 HTTP 客户端：获取 necessi / agent-node 发布镜像的
// 远程 tag 列表，以及构造 docker pull 用的 auth 配置。
class RegistryClient {
 public:
  // 从极狐仓库拉取 necessi 发布镜像远程版本列表；失败返回 false
  static bool ListRemoteVersions(ServerType type,
                                 std::vector<std::string> &versions);
  // 从极狐仓库拉取 agent-node 发布镜像远程版本列表；失败返回 false
  static bool ListAgentRemoteVersions(std::vector<std::string> &versions);
  // necessi 仓库凭据构造 docker pull 用的 auth 配置
  static std::string MakeDockerAuthJson();
  // agent-node 仓库凭据构造 docker pull 用的 auth 配置（greenseer 独立账号）
  static std::string MakeGreenseerDockerAuthJson();
};

}  // namespace greenseer
