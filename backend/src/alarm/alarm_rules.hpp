#pragma once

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
//   3. 服务器状态 ONLINE -> 非 ONLINE；容器状态 RUNNING -> 非 RUNNING
// 阈值规则为边沿触发：进入告警态发一条，回落后再次超限才会重发；
// 状态规则为迁移触发：首次上报即非 ONLINE/RUNNING 不算迁移、不告警。
// 发送在独立工作线程执行（AlarmReporter 内部再串行），避免飞书 HTTP
// 超时阻塞 MQTT 报告回调线程。
class AlarmRuleEngine {
 public:
  AlarmRuleEngine(AlarmReporter &reporter, ServerDao &server_dao);
  ~AlarmRuleEngine();

  AlarmRuleEngine(const AlarmRuleEngine &) = delete;
  AlarmRuleEngine &operator=(const AlarmRuleEngine &) = delete;

  // MQTT 报告回调（paho 线程）：按主题解析 site_id/server_id 后评估规则
  void OnServerReport(const std::string &topic, const ServerReport &report);

 private:
  // 连续超限计数（内存/磁盘共用）
  struct ThresholdState {
    int consecutive = 0;
    bool alarming = false;
  };

  void HandleServerStatus(const std::string &server_id,
                          const ServerStatusReport &info);
  void HandleServerMemory(const std::string &server_id,
                          const ServerMemoryReport &report);
  void HandleServerDisk(const std::string &server_id,
                        const ServerDiskReport &report);
  void HandleContainers(const std::string &server_id,
                        const ContainerStatusReport &report);
  // 阈值评估：达标计数，满 kConsecutiveThreshold 且未在告警态时调用
  // notify（惰性构建并入队，告警文案含 DB 查询）；未达标清零并退出
  // 告警态，保证回落后再次超限会重新告警
  static void EvaluateThreshold(bool exceeded, ThresholdState &state,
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

  void Enqueue(FeishuCardTemplate card);
  void WorkerLoop();

  AlarmReporter &reporter_;
  ServerDao &server_dao_;

  // 规则评估状态：OnServerReport 只在 paho 回调线程调用，mutex 兜底
  // （并保护下方容器状态遍历与 DB 查询的一致性）
  std::mutex mutex_;
  std::map<std::string, ThresholdState> server_memory_;  // key: server_id
  std::map<std::string, ThresholdState> server_disk_;    // key: server_id
  std::map<std::string, ThresholdState>
      container_memory_;                         // key: server_id/容器名
  std::map<std::string, int> server_status_;     // key: server_id
  std::map<std::string, int> container_status_;  // key: server_id/容器名

  // 发送队列：评估线程入队，工作线程出队发送
  std::mutex queue_mutex_;
  std::condition_variable queue_cv_;
  std::deque<FeishuCardTemplate> queue_;
  bool stopped_ = false;
  std::thread worker_;
};

}  // namespace greenseer
