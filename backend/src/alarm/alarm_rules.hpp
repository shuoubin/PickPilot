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
#include <vector>

#include "alarm/alarm_reporter.hpp"
#include "server_status_mqtt.pb.h"

namespace greenseer {

class ServerDao;
class WorkstationDao;
class SiteDao;

// 告警规则引擎：评估 MQTT 报告流（paho 回调线程 → OnServerReport），
// 只记录状态；由墙钟对齐的 tick 线程定时批量建卡并经 AlarmReporter
// 发送飞书卡片模板告警（发送在独立工作线程执行，避免飞书 HTTP 超时
// 阻塞任何评估/调度线程）。规则（6 张卡片）：
//   1. 每 5 分钟 tick（分钟数 %5==0）：容器状态非 RUNNING/HEALTHY 且
//      连续超过 5 分钟 → 容器下线卡；服务器状态 OFFLINE 且连续超过
//      5 分钟 → 服务器下线卡（SLEEPING 为正常运维状态，不计异常）。
//      持续异常期间每个 tick 重复上报；无符合条件的实体不发卡。
//   2. 每 5 分钟 tick：状态从持续超过 5 分钟的异常恢复（容器回到
//      RUNNING/HEALTHY；服务器回到 ONLINE/SLEEPING）→ 恢复提示卡，
//      附异常持续时长。恢复按帧检测缓冲，每段异常只记一次。
//   3. 每小时整点 tick：汇总过去一小时窗口内指标超限的实体 →
//      容器/服务器异常指标卡，同一实体只记最近一次记录；服务器内存
//      与磁盘同时超限时合并为同一 alarm_info（换行分行）。
//      内存阈值 90%、磁盘阈值 85%，连续 5 次上报超限即达标。
//   4. 服务器满足下线卡条件（OFFLINE 且持续 >= 5 分钟）后，其名下
//      容器的所有卡片（下线/恢复/指标）全部静默：整机离线由服务器
//      下线卡统一表达，避免 agent 停机后冻结的容器状态重复刷容器卡。
class AlarmRuleEngine {
 public:
  AlarmRuleEngine(AlarmReporter &reporter, ServerDao &server_dao,
                  WorkstationDao &workstation_dao, SiteDao &site_dao);
  ~AlarmRuleEngine();

  AlarmRuleEngine(const AlarmRuleEngine &) = delete;
  AlarmRuleEngine &operator=(const AlarmRuleEngine &) = delete;

  // MQTT 报告回调（paho 线程）：按主题解析 site_id/server_id 后记录状态
  void OnServerReport(const std::string &topic, const ServerReport &report);

  // 服务器删除后清理其全部告警状态（删除接口即时调用；RefreshHostedWorkstations
  // 每 tick 校验存在性兜底），避免已删除服务器的 OFFLINE 状态永久刷下线卡
  void RemoveServer(const std::string &server_id);

 private:
  // 指标阈值状态：连续超限计数（上限 kConsecutiveThreshold），正常帧
  // 清零；满 5 次即在该小时窗口内留下记录
  struct MetricState {
    int consecutive = 0;
  };

  // 状态规则状态：status=-1 表示首次观测（尚未建立前一状态）。
  // anomaly_from/to 仅在当前处于异常态时有效：anomaly_from 为进入
  // 异常前的状态（-1=首报即异常，卡片显示 UNKNOWN），anomaly_to 为
  // 进入异常时的首个异常状态（异常态内部迁移不更新）。
  // anomaly_start(_wall) 为异常起点：steady 用于时长计算（抗系统时间
  // 调整），system 用于卡片 alarm_time 展示。
  struct StatusState {
    int status = -1;
    int anomaly_from = -1;
    int anomaly_to = -1;
    std::chrono::steady_clock::time_point anomaly_start{};
    std::chrono::system_clock::time_point anomaly_start_wall{};
  };

  // 小时窗口内的指标记录：alarm_time 为该实体最近一次达标帧的墙钟
  // 时间，percent 为最近一次达标帧的百分比（"最新记录"语义）
  struct MetricWindowRecord {
    std::chrono::system_clock::time_point alarm_time{};
    long double percent = 0.0L;
  };

  // 恢复事件缓冲（tick 之间按帧检测，5 分钟 tick 时随恢复提示卡批量消费）
  struct RecoveryEvent {
    std::string entity;   // server_id 或 "server_id/容器名"
    std::string display;  // 容器名（服务器条目为空）
    int prev = -1;
    int next = -1;
    std::chrono::steady_clock::duration elapsed{};
    std::chrono::system_clock::time_point note_time{};  // 恢复检测的墙钟时间
  };

  // 5 分钟 tick 的下线快照条目（锁内快照，锁外建卡用）
  struct OfflineEntry {
    std::string entity;   // server_id 或 "server_id/容器名"
    std::string display;  // 容器名（服务器条目为空）
    int prev = -1;
    int next = -1;
    std::chrono::system_clock::time_point anomaly_start_wall{};
  };

  void HandleServerStatus(const std::string &server_id,
                          const ServerStatusReport &info);
  void HandleServerMemory(const std::string &server_id,
                          const ServerMemoryReport &report);
  void HandleServerDisk(const std::string &server_id,
                        const ServerDiskReport &report);
  void HandleContainers(const std::string &server_id,
                        const ContainerStatusReport &report);
  // 阈值达标记录：满 kConsecutiveThreshold 后每帧刷新小时窗口记录
  // （最新 percent + alarm_time）；未达标清零。total/limit==0 视为缺数据
  static void RecordMetric(bool exceeded, MetricState &state,
                           std::chrono::system_clock::time_point now_wall,
                           long double percent,
                           std::map<std::string, MetricWindowRecord> &window,
                           const std::string &key);

  // tick 调度与批量出卡
  void TickLoop();
  void RunFiveMinuteTick(std::chrono::system_clock::time_point tick);
  void RunHourlyTick(std::chrono::system_clock::time_point tick);
  // 按各 server 的活跃 VIP 刷新托管工位名集合（DB 查询在锁外，
  // paho 线程保持不碰 DB）
  void RefreshHostedWorkstations();

  // 服务器展示信息：查询失败回退 server_id（出卡时才查库，tick 线程）
  std::string ServerName(const std::string &server_id);
  std::string ServerContextBrief(const std::string &server_id);

  void Enqueue(FeishuCardTemplate card);
  void WorkerLoop();

  AlarmReporter &reporter_;
  ServerDao &server_dao_;
  WorkstationDao &workstation_dao_;
  SiteDao &site_dao_;

  // 规则评估状态：OnServerReport 只在 paho 回调线程调用，mutex 兜底
  // （并保护 tick 线程的窗口/恢复缓冲快照消费）
  std::mutex mutex_;
  std::map<std::string, MetricState> server_memory_;  // key: server_id
  std::map<std::string, MetricState> server_disk_;    // key: server_id
  std::map<std::string, MetricState>
      container_memory_;  // key: server_id/容器名
  std::map<std::string, StatusState> server_status_;  // key: server_id
  std::map<std::string, StatusState>
      container_status_;  // key: server_id/容器名
  // 托管过滤（备用 VIP 工位容器不告警）：server_id → 场地/活跃 VIP/
  // 托管工位名集合。server_site_/server_active_vips_ 随报告帧更新；
  // hosted_workstations_ 由 RefreshHostedWorkstations 在 tick 刷新。
  // 缺条目 = 不过滤（非 VIP 托管服务器/首 tick 前/DB 查询失败）；
  // 空集合 = VIP 托管服务器当前无活跃 VIP（备用机），过滤全部容器
  std::map<std::string, std::string> server_site_;
  std::map<std::string, std::vector<std::string>> server_active_vips_;
  std::map<std::string, std::unordered_set<std::string>> hosted_workstations_;
  // 生产环境过滤：site_id → 是否生产环境。非生产场地全部告警静默
  // （出卡前按 server_site_ 反查）。RefreshHostedWorkstations 每 tick 刷新，
  // 缺条目/查询失败按生产环境处理（保守不过滤）。
  std::map<std::string, bool> site_production_;
  // 小时窗口：整点 tick 消费后清空
  std::map<std::string, MetricWindowRecord> server_memory_window_;
  std::map<std::string, MetricWindowRecord> server_disk_window_;
  std::map<std::string, MetricWindowRecord> container_memory_window_;
  // 恢复事件缓冲：5 分钟 tick 消费
  std::deque<RecoveryEvent> server_recoveries_;
  std::deque<RecoveryEvent> container_recoveries_;

  // 发送队列：tick 线程入队，工作线程出队发送
  std::mutex queue_mutex_;
  std::condition_variable queue_cv_;
  std::deque<FeishuCardTemplate> queue_;
  bool stopped_ = false;
  std::thread worker_;

  // tick 线程（墙钟对齐）：tick_mutex_/tick_cv_ 仅用于停机唤醒，
  // 不与 mutex_ 嵌套
  std::mutex tick_mutex_;
  std::condition_variable tick_cv_;
  bool tick_stopped_ = false;
  std::thread tick_thread_;
};

}  // namespace greenseer
