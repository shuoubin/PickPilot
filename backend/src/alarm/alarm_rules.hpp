#pragma once

#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_set>

#include "alarm/alarm_reporter.hpp"
#include "server_status_mqtt.pb.h"

namespace greenseer {

class ServerDao;

// 告警规则引擎：评估 MQTT 报告流（paho 回调线程 → OnServerReport），
// 命中规则后经 AlarmReporter 发送飞书卡片模板告警（服务器/容器共用
// 同一模板，模板变量按告警类型填充）。规则：
//   1. 服务器/容器内存使用率 >= 90%，连续 3 次上报触发
//   2. 服务器磁盘使用率 >= 85%，连续 3 次上报触发
//   3. 服务器状态 ONLINE -> 非 ONLINE；容器状态 RUNNING/HEALTHY ->
//      其他（含 UNHEALTHY，即 running 但健康检查失败）
// 阈值规则无边沿触发、仅受冷却时间约束：连续 3 次超限且距上次告警
// 超过 cooldown 即发一条，持续超限期间每过一个冷却期再发一条，正常帧
// 清零计数（回落后再次超限需重新累计 3 次）。cooldown=0 表示不冷却
// （持续超限将每帧告警）。
// 状态规则为迁移触发、不受冷却：进入异常态（服务器非 ONLINE，含
// SLEEPING；容器非 RUNNING/HEALTHY，含 UNHEALTHY）发异常告警；回到
// ONLINE、RUNNING/HEALTHY 发恢复记录并附异常持续时长。首次上报即
// 异常不发异常告警，但记录起点，恢复时按首见起算时长。异常态内部
// 迁移（如 OFFLINE<->SLEEPING）不告警、不重置起点。
// 发送在独立工作线程执行（AlarmReporter 内部再串行），避免飞书 HTTP
// 超时阻塞 MQTT 报告回调线程。
class AlarmRuleEngine {
 public:
  AlarmRuleEngine(AlarmReporter &reporter, ServerDao &server_dao,
                  std::chrono::seconds cooldown);
  ~AlarmRuleEngine();

  AlarmRuleEngine(const AlarmRuleEngine &) = delete;
  AlarmRuleEngine &operator=(const AlarmRuleEngine &) = delete;

  // MQTT 报告回调（paho 线程）：按主题解析 site_id/server_id 后评估规则
  void OnServerReport(const std::string &topic, const ServerReport &report);

 private:
  // 阈值规则状态：连续超限计数 + 上次告警时间点（steady_clock 纪元
  // 默认值保证首次告警不受冷却限制）
  struct ThresholdState {
    int consecutive = 0;
    std::chrono::steady_clock::time_point last_alarm{};
  };

  // 状态迁移规则状态：status=-1 表示首次观测（尚未建立前一状态）；
  // anomaly_start 仅在当前处于异常态时有效，恢复时用于计算异常时长
  struct StatusState {
    int status = -1;
    std::chrono::steady_clock::time_point anomaly_start{};
  };

  void HandleServerStatus(const std::string &server_id,
                          const ServerStatusReport &info);
  void HandleServerMemory(const std::string &server_id,
                          const ServerMemoryReport &report);
  void HandleServerDisk(const std::string &server_id,
                        const ServerDiskReport &report);
  void HandleContainers(const std::string &server_id,
                        const ContainerStatusReport &report);
  // 阈值评估：达标计数，满 kConsecutiveThreshold 且距上次告警超过冷却期
  // 时调用 notify（惰性构建并入队，告警文案含 DB 查询）；未达标清零。
  // 冷却期内不发，consecutive 保持满值，冷却结束后的下一帧立即补发；
  // 持续超限期间每过一个冷却期再发一条（无边沿触发）
  void EvaluateThreshold(bool exceeded, ThresholdState &state,
                         std::chrono::steady_clock::time_point now,
                         const std::function<void()> &notify);

  // 服务器展示信息：查询失败回退 server_id（告警触发时才查库）
  std::string ServerName(const std::string &server_id);
  std::string ServerContextBrief(const std::string &server_id);
  FeishuCardTemplate ServerMemoryAlarmCard(const std::string &server_id,
                                           long double percent);
  FeishuCardTemplate ServerDiskAlarmCard(const std::string &server_id,
                                         long double percent);
  FeishuCardTemplate ServerStatusAlarmCard(const std::string &server_id,
                                           int prev, int next);
  FeishuCardTemplate ContainerMemoryAlarmCard(const std::string &container_name,
                                              long double percent,
                                              const std::string &server_id);
  FeishuCardTemplate ContainerStatusAlarmCard(const std::string &container_name,
                                              int prev, int next,
                                              const std::string &server_id);
  // 恢复记录卡片：alarm_info 附异常持续时长（elapsed 为 steady_clock
  // 差值，不受系统时间调整影响）
  FeishuCardTemplate ServerRecoveryCard(
      const std::string &server_id, int prev, int next,
      std::chrono::steady_clock::duration elapsed);
  FeishuCardTemplate ContainerRecoveryCard(
      const std::string &container_name, int prev, int next,
      const std::string &server_id,
      std::chrono::steady_clock::duration elapsed);

  void Enqueue(FeishuCardTemplate card);
  void WorkerLoop();

  AlarmReporter &reporter_;
  ServerDao &server_dao_;
  const std::chrono::seconds cooldown_;  // 阈值告警冷却时间（0 = 不冷却）

  // 规则评估状态：OnServerReport 只在 paho 回调线程调用，mutex 兜底
  // （并保护下方容器状态遍历与 DB 查询的一致性）
  std::mutex mutex_;
  std::map<std::string, ThresholdState> server_memory_;  // key: server_id
  std::map<std::string, ThresholdState> server_disk_;    // key: server_id
  std::map<std::string, ThresholdState>
      container_memory_;  // key: server_id/容器名
  std::map<std::string, StatusState> server_status_;  // key: server_id
  std::map<std::string, StatusState>
      container_status_;  // key: server_id/容器名

  // 发送队列：评估线程入队，工作线程出队发送
  std::mutex queue_mutex_;
  std::condition_variable queue_cv_;
  std::deque<FeishuCardTemplate> queue_;
  bool stopped_ = false;
  std::thread worker_;
};

}  // namespace greenseer
