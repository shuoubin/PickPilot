#pragma once

#include <crow/json.h>
#include <google/protobuf/repeated_ptr_field.h>

#include <string>
#include <vector>

namespace greenseer {

// agent 更新配置三列表的共享工具（server_api 单条更新与批量执行器共用）。

// 轻校验（深层合法性由 daemon 在 create 时裁决，错误经 agent 回复透传）：
// env 需为 KEY=VALUE，volumes 需为 host:container。
// 返回空串表示通过，否则为错误消息
// NOLINTBEGIN(bugprone-easily-swappable-parameters)
inline std::string ValidateAgentConfigLists(
    const google::protobuf::RepeatedPtrField<std::string> &env,
    const google::protobuf::RepeatedPtrField<std::string> &volumes) {
  for (const auto &entry : env) {
    if (entry.find('=') == std::string::npos) {
      return "env 配置项格式无效（需为 KEY=VALUE）：" + entry;
    }
  }
  for (const auto &entry : volumes) {
    if (entry.find(':') == std::string::npos) {
      return "volumes 配置项格式无效（需为 宿主机:容器）：" + entry;
    }
  }
  return {};
}
// NOLINTEND(bugprone-easily-swappable-parameters)

// 配置快照（审计用）：{"use_local_image": bool, "env": [...],
// "entrypoint": [...], "volumes": [...]}。
// StringList 为任意可迭代的字符串容器（proto RepeatedPtrField 或
// std::vector<std::string>），server_api 与批量执行器共用
template <typename StringList>
inline std::string AgentConfigListsToJson(const StringList &env,
                                          const StringList &entrypoint,
                                          const StringList &volumes,
                                          bool use_local_image) {
  crow::json::wvalue snapshot;
  snapshot["use_local_image"] = use_local_image;
  snapshot["env"] = std::vector<std::string>(env.begin(), env.end());
  snapshot["entrypoint"] =
      std::vector<std::string>(entrypoint.begin(), entrypoint.end());
  snapshot["volumes"] =
      std::vector<std::string>(volumes.begin(), volumes.end());
  return snapshot.dump();
}

}  // namespace greenseer
