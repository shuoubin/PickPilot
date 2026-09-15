#pragma once

#include <cstdint>
#include <mongocxx/pool.hpp>
#include <string>
#include <string_view>
#include <vector>

#include "auth/auth_context.hpp"
#include "batch_http.pb.h"

namespace greenseer {

// 批量任务类型（batch_job.type；API 提交、executor 执行、前端展示共用）
inline constexpr std::string_view kBatchTypeContainerStart = "container_start";
inline constexpr std::string_view kBatchTypeContainerStop = "container_stop";
inline constexpr std::string_view kBatchTypeContainerRestart =
    "container_restart";
inline constexpr std::string_view kBatchTypeNecessiUpdate = "necessi_update";
inline constexpr std::string_view kBatchTypeServerSleep = "server_sleep";
inline constexpr std::string_view kBatchTypeServerWake = "server_wake";
inline constexpr std::string_view kBatchTypeAgentUpdate = "agent_update";

// 任务级状态
inline constexpr std::string_view kBatchJobPending = "pending";
inline constexpr std::string_view kBatchJobRunning = "running";
inline constexpr std::string_view kBatchJobSuccess = "success";
inline constexpr std::string_view kBatchJobPartial = "partial";
inline constexpr std::string_view kBatchJobFailed = "failed";
inline constexpr std::string_view kBatchJobInterrupted = "interrupted";
inline constexpr std::string_view kBatchJobCancelled = "cancelled";

// item 级状态
inline constexpr std::string_view kBatchItemPending = "pending";
inline constexpr std::string_view kBatchItemRunning = "running";
inline constexpr std::string_view kBatchItemSuccess = "success";
inline constexpr std::string_view kBatchItemPartial = "partial";
inline constexpr std::string_view kBatchItemFailed = "failed";

// 批量任务 item（提交时校验后快照，执行期由 executor 就地更新）
struct BatchItemDoc {
  std::string
      target_id;  // workstation_id（容器/necessi）或 server_id（服务器操作）
  std::string target_name;   // 展示名快照（服务器名/工位名）
  std::string container_id;  // 容器操作：容器名
  std::string server_id;     // necessi：托管服务器（拉镜像路由）
  std::string site_id;       // 权限过滤与 MQTT 路由
  std::string state;         // kBatchItem*
  std::string message;
  // agent 更新：该服务器的启动配置覆盖（空列表 = 继承旧配置）
  std::vector<std::string> env;
  std::vector<std::string> entrypoint;
  std::vector<std::string> volumes;
  int64_t started_at{0};
  int64_t finished_at{0};
};

// 操作参数快照（存 batch_job.params，JSON 字符串；执行期由 executor 解析
// 重建 MQTT 请求，提交时的参数即使前端不传也不受影响）。
// agent 更新的启动配置按 item 存放（各服务器不同，见 BatchItemDoc）
struct BatchJobParams {
  std::string version;
  bool is_local{false};         // necessi：镜像来源（本地/远程）
  bool use_local_image{false};  // agent 更新：镜像来源

  std::string ToJson() const;
  static bool FromJson(const std::string &json, BatchJobParams &out);
};

struct BatchJobDoc {
  std::string job_id;
  std::string creator;       // user_id
  std::string creator_name;  // username
  std::string type;          // kBatchType*
  std::string state;         // kBatchJob*
  int64_t created_at{0};
  int64_t started_at{0};
  int64_t finished_at{0};
  std::vector<std::string> site_ids;  // 涉及场地（非管理员列表过滤）
  std::string params;                 // BatchJobParams::ToJson
  int32_t total_count{0};
  int32_t success_count{0};  // 含 partial
  int32_t failed_count{0};
  std::vector<BatchItemDoc> items;  // 创建后顺序不变，按 index 就地更新
};

// batch_job 集合的持久化（necessi 库）。任务提交即落库，执行器轮询认领，
// 进度逐 item 就地更新；前端列表/详情按 site_ids 过滤权限。
class BatchJobDao {
 public:
  explicit BatchJobDao(mongocxx::pool &pool);

  // 创建任务（items 已含校验结果快照）；成功回填 job_id
  bool Insert(const BatchJobDoc &job, std::string &job_id);
  // 列表：非管理员仅返回 site_ids 含本人场地的任务；按 created_at 倒序；
  // 只投影汇总字段（排除 items），page_size 上限 100
  bool List(const AuthContext &auth, int32_t page_size, int32_t page_offset,
            ListBatchJobsHttpResponse &res);
  // 详情：同上权限过滤；无权访问与不存在区分返回
  enum class GetResult { kOk, kNotFound, kForbidden };
  GetResult Get(const std::string &job_id, const AuthContext &auth,
                GetBatchJobHttpResponse &res);
  // 原子认领：pending → running + started_at，按 created_at 升序；
  // 无 pending 任务或 DB 异常返回 false
  bool ClaimNextPending(BatchJobDoc &job);
  // 按 index 更新 item（$set items.<i>.state/message/started_at/finished_at，
  // 数组从不重排）；state 为 success/partial 时 $inc success_count，
  // failed 时 $inc failed_count
  bool UpdateItem(const std::string &job_id, int32_t index,
                  const std::string &state, const std::string &message,
                  int64_t started_at, int64_t finished_at);
  // 结束任务：$set state + finished_at
  bool Finish(const std::string &job_id, const std::string &state);
  // 轻量查询任务状态与创建者（取消接口用）；不存在返回 false
  bool GetState(const std::string &job_id, std::string &state,
                std::string &creator);
  // 取消 pending 任务（只对 state=pending 原子生效，防与 executor 认领
  // 竞态）：pending item 重写为 failed("任务已取消")，state=cancelled
  bool MarkCancelled(const std::string &job_id);
  // 启动时兜底：running 任务 → interrupted，running item → failed
  // （"后端重启，任务中断"）。崩溃留下的 running 任务最多一个（单 worker
  // 内联执行）
  void MarkRunningInterrupted();
  // 保留策略：删除 created_at 早于 before_ms 的任务（启动时 + 每 24h 调用）
  void DeleteOlderThan(int64_t before_ms);

 private:
  mongocxx::pool &pool_;
};

}  // namespace greenseer
