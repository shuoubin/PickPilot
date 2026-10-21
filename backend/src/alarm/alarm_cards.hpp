#pragma once

// 告警卡片文案与共享判定的内部头：常量 + 纯函数（无状态），仅供
// alarm_rules.cpp / alarm_rules_tick.cpp 使用，勿在 alarm/ 之外 include。

#include <chrono>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <unordered_set>

namespace greenseer {

// 告警规则阈值（百分比）
inline constexpr double kMemoryThresholdPercent = 90.0;
inline constexpr double kDiskThresholdPercent = 85.0;
// 连续超限上报次数（内存/磁盘帧 3s、容器帧 5s 周期）
inline constexpr int kConsecutiveThreshold = 5;
// 下线/恢复判定：异常需持续达到的最短时长
inline constexpr auto kMinAnomalyDuration = std::chrono::minutes(5);
// docker ContainerState（见 container_status_mqtt.proto 注释），2 = RUNNING
inline constexpr int32_t kContainerStateRunning = 2;
// running 的 healthcheck 细分（agent 仅对配置了 healthcheck 的容器上报），
// 8 = HEALTHY 视为正常，9 = UNHEALTHY 落入异常（非 RUNNING 分支）
inline constexpr int32_t kContainerStateHealthy = 8;

// 卡片时间字段统一用 "YYYY-MM-DD HH:MM:SS" 格式（TZ=Asia/Shanghai，
// backend main.cpp 已设置）
std::string FormatWallTime(std::chrono::system_clock::time_point time_point);
// 卡片窗口起止时间只用 "HH:mm"（begin_time/end_time 字段用）
std::string FormatWallTimeHM(std::chrono::system_clock::time_point time_point);
// 异常持续时长文案：<60s 显示秒，否则 分+秒；满 1 小时显示 时+分+秒
// （恢复提示用）
std::string FormatElapsed(std::chrono::steady_clock::duration elapsed);

const char *ServerStateName(int state);
const char *ContainerStateName(int32_t status);
using StateNameFn = const char *(*)(int);

// 容器状态是否异常：正常 = RUNNING/HEALTHY（仅配置了 healthcheck 的
// 容器上报 HEALTHY/UNHEALTHY 细分），其余（含 UNHEALTHY）为异常
bool IsContainerAnomaly(int32_t status);

// 单行文案构建（与现网卡片文案风格一致）
std::string MemoryLine(const std::string &ctx, long double percent);
std::string DiskLine(const std::string &ctx, long double percent);
// prev==-1 表示首报即异常：无前一状态，直接写当前状态（如 UNHEALTHY/
// OFFLINE），不写 "UNKNOWN -> xxx"
std::string StatusChangeLine(const std::string &ctx, StateNameFn name_fn,
                             int prev, int next);
std::string RecoveryNoteLine(const std::string &ctx, StateNameFn name_fn,
                             int prev, int next,
                             std::chrono::steady_clock::duration elapsed);

// 容器状态 key（server_id/容器名）与两段解析
bool IsContainerKeyOfServer(const std::string &key,
                            const std::string &server_id);
std::string ServerIdOfKey(const std::string &key);
std::string ContainerNameOfKey(const std::string &key);

// 托管过滤判定：server 的托管集合存在且容器工位不在其中 → 需要过滤
// （备用 VIP 工位未挂本机，其停止容器不算异常）。无托管集合（非 VIP
// 托管服务器/首 tick 前/查询失败）或容器名解析失败 → 保守不过滤；
// 空集合（备用机无活跃 VIP）→ 全部过滤。
// server_id/container_name 与容器 key（server_id/容器名）两段一一对应，
// 调用点传具名局部变量
bool IsContainerUnhosted(  // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
    const std::string &server_id, const std::string &container_name,
    const std::map<std::string, std::unordered_set<std::string>> &hosted);

}  // namespace greenseer
