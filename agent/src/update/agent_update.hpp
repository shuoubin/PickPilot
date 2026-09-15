#pragma once

#include <chrono>
#include <string>
#include <string_view>
#include <vector>

namespace greenseer {

// agent 自更新的部署契约：容器名固定为 <容器前缀>-<version>
// （version 与镜像 tag 一致），agent 通过编译期 GREENSSER_VERSION 得知
// 自身容器名；新容器用带版本号的名字创建，天然不与旧容器冲突。
// 容器前缀默认 kAgentContainerPrefix，可用 --agent_container_prefix
// 覆盖（部署级设置，不参与启动参数覆盖）。
// 历史部署的容器名为无版本号的纯前缀名（如 agent-node），统一按旧版
// 容器处理（可作为自更新起点、回滚点，也会被 groom 停/清）。
inline constexpr std::string_view kAgentContainerPrefix = "agent-node";
// agent 发布镜像在 Jihulab registry 上的公共前缀
inline constexpr std::string_view kAgentImagePrefix =
    "registry.jihulab.com/yincheng/greenseer/agent-node";

// 版本化容器名（部署契约：容器名 = 前缀 + 编译期版本号）
std::string SelfAgentContainerName(const std::string &prefix);

// 解析自身容器名：优先版本化容器名，取不到时回退到无版本号的旧版容器名
// （兼容历史部署）。均不存在（裸二进制运行）返回空串。
std::string ResolveSelfAgentContainerName(const std::string &docker_host,
                                          const std::string &prefix);

// 将 inspect 返回的容器配置克隆为 docker create 请求体，替换镜像并按
// env/entrypoint/volumes 覆盖新容器配置（空列表 = 继承克隆值，
// 非空 = 完整替换对应字段；entrypoint 非空时清空 Cmd，统一为
// 完整启动命令形式）。克隆失败返回空串。
std::string BuildAgentContainerConfigFromInspect(
    const std::string &inspect_json, const std::string &new_image,
    const std::vector<std::string> &env,
    const std::vector<std::string> &entrypoint,
    const std::vector<std::string> &volumes);

// 采集旧容器实际 docker 配置（更新弹窗预填用）：env = Config.Env、
// entrypoint = Config.Entrypoint + Config.Cmd 合并的完整启动命令、
// volumes = HostConfig.Binds。成功返回 true；解析不到自身容器（裸二进制
// 运行/自我识别失败）或 inspect 失败返回 false——调用方须显式报错，
// 不能把「解析失败」伪装成「配置为空」
bool CollectAgentContainerConfig(const std::string &docker_host,
                                 const std::string &prefix,
                                 std::vector<std::string> &env,
                                 std::vector<std::string> &entrypoint,
                                 std::vector<std::string> &volumes);

// 清理 agent 容器残留，保证一机一 agent。匹配范围 = <prefix>-<version>
// 版本化容器名 ∪ 无版本号的旧版容器名（纯前缀）：
//   - 已停止（EXITED/CREATED）的非自身 agent 容器：保留最近一个
//     （Created 最新）作为回滚点，其余删除；
//   - stop_running_duplicates 为 true 时，停掉运行中的非自身 agent
//     容器（不删除，停下的容器即成为回滚点）。
// 仅在能解析到自身容器时生效（裸二进制运行时避免误伤宿主其它容器）。
void GroomAgentContainers(const std::string &docker_host,
                          const std::string &prefix,
                          bool stop_running_duplicates);

// 自更新收尾（须在新容器已运行、MQTT 回复已入队后调用）：等待回复送达，
// 将自身容器（self_container_name，调用方用 ResolveSelfAgentContainerName
// 解析）重启策略改为 no 后退出进程（显式退出不触发 restart），旧容器残留
// 由新 agent 的 groom 清理。进程内退出，不会返回。
[[noreturn]] void SelfTerminateAfterUpdate(
    const std::string &docker_host, const std::string &self_container_name);

}  // namespace greenseer
