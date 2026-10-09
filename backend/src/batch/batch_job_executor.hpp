#pragma once

#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>

#include "db/agent_update_dao.hpp"
#include "db/batch_job_dao.hpp"
#include "db/server_dao.hpp"
#include "db/update_version_dao.hpp"
#include "db/workstation_dao.hpp"
#include "mqtt/mqtt_client.hpp"

namespace greenseer {

// 批量任务执行器：单 worker 轮询 DB 认领 pending 任务并执行（任务间串行，
// 执行期间新提交的任务排队等待）；任务内跨目标并发（上限 kMaxConcurrent）、
// 同目标严格串行——agent 单 worker 串行执行命令，同目标并发只会互相拖慢，
// 且排在队列尾部的命令可能等不到自己那份超时窗口。
// necessi 远程镜像（is_local=false）先按服务器去重拉取（占用并发额度，
// 失败则该服务器全部 item 判失败），成功后才逐工位更新。
//
// 任务终止（RequestCancel + 取消旗标）：停止调度新 item，在途 item 的
// MQTT 等待 ≤200ms 内中断并落库 failed("任务已取消")，任务数秒内结束。
// 注意是尽力而为：已发布到 agent 的 MQTT 命令无法撤回，agent 侧可能仍
// 执行完该条 docker 操作（启/停幂等，影响可控）。
//
// 已知行为：批量停止容器 ≥5 分钟后告警引擎会发容器下线卡（与单条停止
// 一致），暂不做批量告警抑制。
class BatchJobExecutor {
 public:
  BatchJobExecutor(BatchJobDao &dao, WorkstationDao &workstation_dao,
                   ServerDao &server_dao, UpdateVersionDao &update_version_dao,
                   AgentUpdateDao &agent_update_dao, MqttClient &mqtt_client);
  ~BatchJobExecutor();

  // 幂等：标记中断任务 + 清理过期任务 + 起 worker 线程
  void Start();
  // 停认领；worker 完成当前任务后退出（析构时 join；Server::Stop 会先
  // 停 MQTT 唤醒在途请求，join 不会阻塞）
  void Stop();
  // 请求终止任务（幂等）：未开始的任务在 RunJob 入口直接全标取消；
  // 执行中的任务停止调度、在途 item 经取消旗标立即中止。
  // 与 DAO 的 pending 取消路径互补（认领竞态下由旗标兜底）
  void RequestCancel(const std::string &job_id);

 private:
  struct ItemResult {
    int32_t index{0};  // <0 表示拉镜像哨兵结果（非 item）
    std::string state;
    std::string message;
    int64_t started_at{0};
    int64_t finished_at{0};
  };

  // 命令执行终态（未落库）：由 ExecuteItem 统一落库 running/终态
  struct ItemOutcome {
    std::string state;
    std::string message;
  };

  void WorkerLoop();
  void RunJob(const BatchJobDoc &job);
  // 执行单个 item：先落库 running，按类型分发到各命令执行器，
  // 完成后落库终态；返回供汇总计数
  ItemResult ExecuteItem(const BatchJobDoc &job, const BatchJobParams &params,
                         int32_t index,
                         const std::shared_ptr<std::atomic<bool>> &cancel_flag);
  // 下发请求并等待响应；失败（未连接/超时/被取消）返回 nullopt 并填
  // error，调用方统一落库失败
  std::optional<ServerMqttResponse> RequestCommandReply(
      const BatchItemDoc &item, ServerMqttRequest &request,
      std::chrono::milliseconds timeout,
      const std::shared_ptr<std::atomic<bool>> &cancel_flag,
      std::string &error);
  // 四类命令的执行与结果映射（与单条 API 语义逐字对齐）
  ItemOutcome RunContainerCommand(
      const BatchItemDoc &item, ServerMqttRequest::PayloadCase payload_case,
      const std::shared_ptr<std::atomic<bool>> &cancel_flag);
  ItemOutcome RunNecessiUpdateCommand(
      const BatchItemDoc &item, const BatchJobParams &params,
      const std::shared_ptr<std::atomic<bool>> &cancel_flag);
  ItemOutcome RunServerCommand(
      const BatchItemDoc &item, bool is_sleep,
      const std::shared_ptr<std::atomic<bool>> &cancel_flag);
  ItemOutcome RunAgentUpdateCommand(
      const BatchItemDoc &item, const BatchJobParams &params,
      const std::shared_ptr<std::atomic<bool>> &cancel_flag);
  // necessi 远程拉镜像（server 定向，一次/服务器）；成功 true
  bool PullNecessiImage(const std::string &site_id,
                        const std::string &server_id,
                        const BatchJobParams &params,
                        const std::shared_ptr<std::atomic<bool>> &cancel_flag,
                        std::string &error);
  // 注册/清理任务的取消旗标；返回的旗标若在注册前已被请求取消则置位
  std::shared_ptr<std::atomic<bool>> RegisterCancelFlag(
      const std::string &job_id);
  void CleanupCancel(const std::string &job_id);

  ServerType GetServerTypeById(const std::string &server_id);

  BatchJobDao &dao_;
  WorkstationDao &workstation_dao_;
  ServerDao &server_dao_;
  UpdateVersionDao &update_version_dao_;
  AgentUpdateDao &agent_update_dao_;
  MqttClient &mqtt_client_;
  std::atomic<bool> running_{false};
  std::thread worker_;
  // 取消请求集合（端点写入、RunJob 消费）与活跃任务的取消旗标
  std::mutex cancel_mutex_;
  std::unordered_set<std::string> cancel_set_;
  std::unordered_map<std::string, std::shared_ptr<std::atomic<bool>>>
      cancel_flags_;

  // 与各 api/*.cpp 单条命令的超时一致
  static constexpr std::chrono::milliseconds kContainerTimeout =
      std::chrono::seconds(60);
  static constexpr std::chrono::milliseconds kSleepWakeTimeout =
      std::chrono::seconds(120);
  static constexpr std::chrono::milliseconds kPullTimeout =
      std::chrono::seconds(600);
  static constexpr std::chrono::milliseconds kAgentUpdateTimeout =
      std::chrono::seconds(600);

  static constexpr int kMaxConcurrent = 4;
  static constexpr std::chrono::milliseconds kPollInterval =
      std::chrono::seconds(1);
  static constexpr std::chrono::hours kCleanupInterval = std::chrono::hours(24);
  static constexpr int64_t kJobRetentionMs = 30LL * 24 * 3600 * 1000;
};

}  // namespace greenseer
