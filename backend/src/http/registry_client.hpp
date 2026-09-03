#pragma once

#include <string>
#include <vector>

namespace greenseer {

// Jihulab 容器镜像仓库 HTTP 客户端：获取 necessi / agent-node 发布镜像的
// 远程 tag 列表，以及构造 docker pull 用的 auth 配置。
class RegistryClient {
 public:
  // 从极狐仓库拉取 necessi 发布镜像远程版本列表；失败返回 false
  static bool ListRemoteVersions(std::vector<std::string> &versions);
  // 从极狐仓库拉取 agent-node 发布镜像远程版本列表；失败返回 false
  static bool ListAgentRemoteVersions(std::vector<std::string> &versions);
  static std::string MakeDockerAuthJson();
};

}  // namespace greenseer
