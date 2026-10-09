#include "batch_job_executor.hpp"

#include <absl/log/log.h>
#include <crow/utility.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <deque>
#include <exception>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_set>

#include "api/agent_update_util.hpp"
#include "api/container_request_builder.hpp"
#include "crow/common.h"
#include "db/agent_update_dao.hpp"
#include "db/batch_job_dao.hpp"
#include "db/server_dao.hpp"
#include "db/update_version_dao.hpp"
#include "db/workstation_dao.hpp"
#include "http/registry_client.hpp"
#include "mqtt/mqtt_client.hpp"
#include "mqtt/result_code.hpp"
#include "necessi_util.hpp"
#include "server_http.pb.h"
#include "server_mqtt.pb.h"
#include "server_util.pb.h"
#include "util.pb.h"
#include "workstation_mqtt.pb.h"

namespace greenseer {

namespace {

int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

constexpr std::string_view kCanceledMessage = "服务关闭，命令已取消";
constexpr std::string_view kTimeoutMessage =
    "下发命令超时（目标可能离线/休眠）";
constexpr std::string_view kBadAgentResponse = "agent响应异常";

}  // namespace

BatchJobExecutor::BatchJobExecutor(BatchJobDao &dao,
                                   WorkstationDao &workstation_dao,
                                   ServerDao &server_dao,
                                   UpdateVersionDao &update_version_dao,
                                   AgentUpdateDao &agent_update_dao,
                                   MqttClient &mqtt_client)
    : dao_(dao),
      workstation_dao_(workstation_dao),
      server_dao_(server_dao),
      update_version_dao_(update_version_dao),
      agent_update_dao_(agent_update_dao),
      mqtt_client_(mqtt_client) {}

BatchJobExecutor::~BatchJobExecutor() {
  Stop();
  if (worker_.joinable()) {
    worker_.join();
  }
}

void BatchJobExecutor::Start() {
  if (running_.exchange(true)) {
    return;
  }
  // 崩溃/强杀留下的 running 任务兜底标记；随后才认领新任务
  dao_.MarkRunningInterrupted();
  dao_.DeleteOlderThan(NowMs() - kJobRetentionMs);
  worker_ = std::thread([this] { WorkerLoop(); });
}

void BatchJobExecutor::Stop() {
  running_.exchange(false);
  // worker 执行完当前任务后自行退出；不在此 join（在途 item 的 MQTT 等待
  // 由 Server::Stop 先停 MQTT 唤醒，join 推迟到析构）
}

void BatchJobExecutor::RequestCancel(const std::string &job_id) {
  const std::lock_guard lock(cancel_mutex_);
  cancel_set_.insert(job_id);
  // 任务已在执行：直接置位旗标，在途 item 的等待 ≤200ms 内中断
  const auto iter = cancel_flags_.find(job_id);
  if (iter != cancel_flags_.end()) {
    *iter->second = true;
  }
}

std::shared_ptr<std::atomic<bool>> BatchJobExecutor::RegisterCancelFlag(
    const std::string &job_id) {
  auto flag = std::make_shared<std::atomic<bool>>(false);
  const std::lock_guard lock(cancel_mutex_);
  // 注册前已被请求取消（提交后立刻终止、worker 稍后才认领）：直接置位，
  // RunJob 入口检查后不做任何命令执行
  if (cancel_set_.count(job_id) != 0) {
    *flag = true;
  }
  cancel_flags_[job_id] = flag;
  return flag;
}

void BatchJobExecutor::CleanupCancel(const std::string &job_id) {
  const std::lock_guard lock(cancel_mutex_);
  cancel_set_.erase(job_id);
  cancel_flags_.erase(job_id);
}

void BatchJobExecutor::WorkerLoop() {
  auto last_cleanup = std::chrono::steady_clock::now();
  while (running_) {
    BatchJobDoc job;
    if (dao_.ClaimNextPending(job)) {
      LOG(INFO) << "Claimed batch job: " << job.job_id << " type=" << job.type
                << " items=" << job.items.size();
      RunJob(job);
      continue;
    }
    const auto now = std::chrono::steady_clock::now();
    if (now - last_cleanup >= kCleanupInterval) {
      dao_.DeleteOlderThan(NowMs() - kJobRetentionMs);
      last_cleanup = now;
    }
    std::this_thread::sleep_for(kPollInterval);
  }
}

void BatchJobExecutor::RunJob(const BatchJobDoc &job) {
  const auto cancel_flag = RegisterCancelFlag(job.job_id);

  BatchJobParams params;
  if (!BatchJobParams::FromJson(job.params, params)) {
    LOG(ERROR) << "Batch job params parse failed: " << job.job_id;
    const int64_t now = NowMs();
    for (int32_t i = 0; i < static_cast<int32_t>(job.items.size()); ++i) {
      if (job.items[i].state == kBatchItemPending) {
        dao_.UpdateItem(job.job_id, i, std::string(kBatchItemFailed),
                        "任务参数解析失败", now, now);
      }
    }
    dao_.Finish(job.job_id, std::string(kBatchJobFailed));
    CleanupCancel(job.job_id);
    return;
  }

  // 认领前已收到终止请求：直接全部标记取消，不执行任何命令
  if (*cancel_flag) {
    const int64_t now = NowMs();
    for (int32_t i = 0; i < static_cast<int32_t>(job.items.size()); ++i) {
      if (job.items[i].state == kBatchItemPending) {
        dao_.UpdateItem(job.job_id, i, std::string(kBatchItemFailed),
                        "任务已取消", now, now);
      }
    }
    dao_.Finish(job.job_id, std::string(kBatchJobCancelled));
    LOG(INFO) << "Batch job cancelled before execution: " << job.job_id;
    CleanupCancel(job.job_id);
    return;
  }

  // 远程 necessi 更新：item 车道按 server_id 划分（先拉镜像、后逐工位更新）；
  // 其余类型：车道按 target_id 划分
  const bool remote_pull =
      job.type == kBatchTypeNecessiUpdate && !params.is_local;

  struct Lane {
    std::string key;            // 车道键（remote_pull 时为 server_id）
    std::string pull_site_id;   // 拉镜像路由用
    bool pull_pending = false;  // 拉镜像未执行
    std::deque<int32_t> queue;  // 待执行 item 索引
    std::optional<std::future<ItemResult>> inflight;
  };

  std::map<std::string, Lane> lanes;
  int32_t remaining = 0;
  for (int32_t i = 0; i < static_cast<int32_t>(job.items.size()); ++i) {
    const auto &item = job.items[i];
    if (item.state != kBatchItemPending) {
      continue;
    }
    const std::string lane_key = remote_pull ? item.server_id : item.target_id;
    auto &lane = lanes[lane_key];
    if (lane.key.empty()) {
      lane.key = lane_key;
      if (remote_pull) {
        lane.pull_site_id = item.site_id;
        lane.pull_pending = true;
      }
    }
    lane.queue.push_back(i);
    ++remaining;
  }

  int32_t success = job.success_count;
  int32_t partial = 0;
  int32_t failed = job.failed_count;

  // 拉镜像失败：该车道剩余 item 全部判失败（消息统一为拉取错误）
  const auto fail_lane_items = [&](Lane &lane, const std::string &message) {
    const int64_t now = NowMs();
    while (!lane.queue.empty()) {
      const int32_t idx = lane.queue.front();
      lane.queue.pop_front();
      dao_.UpdateItem(job.job_id, idx, std::string(kBatchItemFailed), message,
                      now, now);
      ++failed;
      --remaining;
    }
  };

  while (remaining > 0 && !*cancel_flag) {
    // 1) 收集已完成的 in-flight 结果
    for (auto it = lanes.begin(); it != lanes.end();) {
      Lane &lane = it->second;
      if (lane.inflight && lane.inflight->wait_for(std::chrono::milliseconds(
                               0)) == std::future_status::ready) {
        ItemResult const result = lane.inflight->get();
        lane.inflight.reset();
        if (result.index < 0) {
          // 拉镜像哨兵
          lane.pull_pending = false;
          if (result.state == kBatchItemFailed) {
            fail_lane_items(lane, result.message);
          }
        } else {
          if (result.state == kBatchItemSuccess) {
            ++success;
          } else if (result.state == kBatchItemPartial) {
            ++success;
            ++partial;
          } else {
            ++failed;
          }
          --remaining;
        }
      }
      if (!lane.inflight && lane.queue.empty() && !lane.pull_pending) {
        it = lanes.erase(it);
      } else {
        ++it;
      }
    }

    // 2) 弹队首执行：并发上限内、车道空闲
    int in_flight = 0;
    for (const auto &[unused, lane] : lanes) {
      if (lane.inflight) {
        ++in_flight;
      }
    }
    for (auto &[unused, lane] : lanes) {
      if (in_flight >= kMaxConcurrent) {
        break;
      }
      if (lane.inflight) {
        continue;
      }
      if (lane.pull_pending) {
        // 按值捕获车道键：结构化绑定不能被 lambda 直接捕获
        const std::string pull_site_id = lane.pull_site_id;
        const std::string lane_key = lane.key;
        lane.inflight =
            std::async(std::launch::async,
                       [this, &params, cancel_flag, pull_site_id, lane_key]() {
                         ItemResult result;
                         result.index = -1;
                         try {
                           std::string error;
                           if (PullNecessiImage(pull_site_id, lane_key, params,
                                                cancel_flag, error)) {
                             result.state = std::string(kBatchItemSuccess);
                             result.message = "镜像拉取成功";
                           } else {
                             result.state = std::string(kBatchItemFailed);
                             result.message = error;
                           }
                         } catch (const std::exception &e) {
                           // 兜底：异常不得经 future.get() 传播
                           // 到 worker 线程（会终止认领循环）
                           LOG(ERROR) << "PullNecessiImage threw: " << e.what();
                           result.state = std::string(kBatchItemFailed);
                           result.message = "拉取镜像异常";
                         }
                         return result;
                       });
        ++in_flight;
        continue;
      }
      if (lane.queue.empty()) {
        continue;
      }
      const int32_t idx = lane.queue.front();
      lane.queue.pop_front();
      lane.inflight = std::async(
          std::launch::async, [this, &job, &params, idx, cancel_flag]() {
            try {
              return ExecuteItem(job, params, idx, cancel_flag);
            } catch (const std::exception &e) {
              // 兜底：异常不得经 future.get() 传播到 worker 线程
              LOG(ERROR) << "ExecuteItem threw: " << e.what();
              ItemResult result;
              result.index = idx;
              result.state = std::string(kBatchItemFailed);
              result.message = "执行异常";
              result.finished_at = NowMs();
              dao_.UpdateItem(job.job_id, idx, result.state, result.message, 0,
                              result.finished_at);
              return result;
            }
          });
      ++in_flight;
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(200));
  }

  // 终止：未开始的 item 标记取消；在途 item 经取消旗标 ≤200ms 内中止
  // （ExecuteItem/PullNecessiImage 自行落库），等待其结束即可
  if (*cancel_flag) {
    for (auto &[unused, lane] : lanes) {
      fail_lane_items(lane, "任务已取消");
      if (lane.inflight) {
        lane.inflight->get();
        lane.inflight.reset();
      }
    }
    dao_.Finish(job.job_id, std::string(kBatchJobCancelled));
    LOG(INFO) << "Batch job cancelled: " << job.job_id;
    CleanupCancel(job.job_id);
    return;
  }

  // 汇总结束态：全成功 → success；有 partial 无 failed → partial；
  // 全失败 → failed；混合 → partial（提交时校验失败的 item 已计入 failed）
  std::string final_state = std::string(kBatchJobPartial);
  if (failed == 0 && partial == 0) {
    final_state = std::string(kBatchJobSuccess);
  } else if (failed == 0) {
    final_state = std::string(kBatchJobPartial);
  } else if (success == 0) {
    final_state = std::string(kBatchJobFailed);
  }
  dao_.Finish(job.job_id, final_state);
  LOG(INFO) << "Batch job finished: " << job.job_id << " state=" << final_state
            << " success=" << success << " failed=" << failed;
  CleanupCancel(job.job_id);
}

BatchJobExecutor::ItemResult BatchJobExecutor::ExecuteItem(
    const BatchJobDoc &job, const BatchJobParams &params, int32_t index,
    const std::shared_ptr<std::atomic<bool>> &cancel_flag) {
  const BatchItemDoc &item = job.items[index];
  const int64_t started_at = NowMs();
  dao_.UpdateItem(job.job_id, index, std::string(kBatchItemRunning), "",
                  started_at, 0);

  // 按类型分发到各命令执行器（与单条 API 语义逐字对齐）
  ItemOutcome outcome;
  if (job.type == kBatchTypeContainerStart ||
      job.type == kBatchTypeContainerStop ||
      job.type == kBatchTypeContainerRestart) {
    ServerMqttRequest::PayloadCase payload_case =
        ServerMqttRequest::kStartContainerMqtt;
    if (job.type == kBatchTypeContainerStop) {
      payload_case = ServerMqttRequest::kStopContainerMqtt;
    } else if (job.type == kBatchTypeContainerRestart) {
      payload_case = ServerMqttRequest::kRestartContainerMqtt;
    }
    outcome = RunContainerCommand(item, payload_case, cancel_flag);
  } else if (job.type == kBatchTypeNecessiUpdate) {
    outcome = RunNecessiUpdateCommand(item, params, cancel_flag);
  } else if (job.type == kBatchTypeServerSleep ||
             job.type == kBatchTypeServerWake) {
    outcome =
        RunServerCommand(item, job.type == kBatchTypeServerSleep, cancel_flag);
  } else if (job.type == kBatchTypeAgentUpdate) {
    outcome = RunAgentUpdateCommand(item, params, cancel_flag);
  } else {
    outcome = {std::string(kBatchItemFailed), "未知任务类型"};
  }

  ItemResult result;
  result.index = index;
  result.started_at = started_at;
  result.state = outcome.state;
  result.message = outcome.message;
  result.finished_at = NowMs();
  dao_.UpdateItem(job.job_id, index, result.state, result.message,
                  result.started_at, result.finished_at);
  return result;
}

std::optional<ServerMqttResponse> BatchJobExecutor::RequestCommandReply(
    const BatchItemDoc &item, ServerMqttRequest &request,
    std::chrono::milliseconds timeout,
    const std::shared_ptr<std::atomic<bool>> &cancel_flag, std::string &error) {
  auto reply = mqtt_client_.Request(item.site_id, item.target_id, request,
                                    timeout, cancel_flag);
  if (!reply) {
    error = *cancel_flag ? "任务已取消" : std::string(kTimeoutMessage);
    return std::nullopt;
  }
  // 服务关闭时 pending 被 Cancel 唤醒的无效消息（payload 未设置）
  if (reply->payload_case() == ServerMqttResponse::PAYLOAD_NOT_SET) {
    error = std::string(kCanceledMessage);
    return std::nullopt;
  }
  return reply;
}

// 容器 start/stop/restart 的 MQTT 载荷都是 DefaultContainerMqttRequest，
// 响应按 payload_case 取对应字段（与 container_api 单条语义对齐）
BatchJobExecutor::ItemOutcome BatchJobExecutor::RunContainerCommand(
    const BatchItemDoc &item, ServerMqttRequest::PayloadCase payload_case,
    const std::shared_ptr<std::atomic<bool>> &cancel_flag) {
  ServerMqttRequest mqtt_request =
      BuildDefaultContainerRequest(payload_case, item.container_id);
  std::string error;
  auto reply = RequestCommandReply(item, mqtt_request, kContainerTimeout,
                                   cancel_flag, error);
  if (!reply) {
    return {std::string(kBatchItemFailed), error};
  }

  const DefaultResponse *resp = nullptr;
  switch (payload_case) {
    case ServerMqttRequest::kStartContainerMqtt:
      if (reply->payload_case() == ServerMqttResponse::kStartContainerMqtt) {
        resp = &reply->start_container_mqtt();
      }
      break;
    case ServerMqttRequest::kStopContainerMqtt:
      if (reply->payload_case() == ServerMqttResponse::kStopContainerMqtt) {
        resp = &reply->stop_container_mqtt();
      }
      break;
    case ServerMqttRequest::kRestartContainerMqtt:
      if (reply->payload_case() == ServerMqttResponse::kRestartContainerMqtt) {
        resp = &reply->restart_container_mqtt();
      }
      break;
    default:
      break;
  }
  if (resp == nullptr) {
    return {std::string(kBatchItemFailed), std::string(kBadAgentResponse)};
  }
  switch (resp->status_code()) {
    case crow::status::NO_CONTENT:
    case crow::status::NOT_MODIFIED:  // start/stop 已处于目标状态，视为成功
      return {std::string(kBatchItemSuccess), resp->message()};
    case crow::status::PARTIAL_CONTENT:
      return {std::string(kBatchItemPartial), resp->message()};
    case crow::status::BAD_REQUEST:
      return {std::string(kBatchItemFailed), resp->message()};
    default:
      return {std::string(kBatchItemFailed),
              resp->message().empty() ? "命令执行失败" : resp->message()};
  }
}

BatchJobExecutor::ItemOutcome BatchJobExecutor::RunNecessiUpdateCommand(
    const BatchItemDoc &item, const BatchJobParams &params,
    const std::shared_ptr<std::atomic<bool>> &cancel_flag) {
  const auto server_type = GetServerTypeById(item.server_id);
  ServerMqttRequest mqtt_request;
  auto *update = mqtt_request.mutable_update_necessi();
  update->set_workstation_id(item.target_id);
  update->set_version(params.version);
  update->set_server_type(server_type);
  std::string error;
  auto reply = RequestCommandReply(item, mqtt_request, kContainerTimeout,
                                   cancel_flag, error);
  if (!reply) {
    return {std::string(kBatchItemFailed), error};
  }
  if (reply->payload_case() != ServerMqttResponse::kUpdateNecessi) {
    return {std::string(kBatchItemFailed), std::string(kBadAgentResponse)};
  }
  const auto &update_result = reply->update_necessi();
  if (update_result.http_response().status_code() != crow::status::OK) {
    return {std::string(kBatchItemFailed),
            update_result.http_response().message().empty()
                ? "necessi更新失败"
                : update_result.http_response().message()};
  }
  // 更新记录与单条一致；写记录失败降级为成功 + 提示
  const std::string container_name =
      std::string("necessi_") + item.target_name + "_" + params.version;
  const std::string image =
      std::string(NecessiImagePrefix(server_type)) + ":" + params.version;
  if (update_version_dao_.Insert(item.target_id, params.version, container_name,
                                 image, update_result.previous_version())) {
    return {std::string(kBatchItemSuccess),
            update_result.http_response().message()};
  }
  LOG(ERROR) << "Image updated but failed to save update record: "
             << item.target_id;
  return {std::string(kBatchItemSuccess), "更新已生效，但保存更新记录失败"};
}

BatchJobExecutor::ItemOutcome BatchJobExecutor::RunServerCommand(
    const BatchItemDoc &item, bool is_sleep,
    const std::shared_ptr<std::atomic<bool>> &cancel_flag) {
  ServerMqttRequest mqtt_request;
  if (is_sleep) {
    mqtt_request.mutable_server_sleep();
  } else {
    mqtt_request.mutable_server_wake();
  }
  std::string error;
  auto reply = RequestCommandReply(item, mqtt_request, kSleepWakeTimeout,
                                   cancel_flag, error);
  if (!reply) {
    return {std::string(kBatchItemFailed), error};
  }
  const bool case_ok =
      is_sleep ? reply->payload_case() == ServerMqttResponse::kServerSleep
               : reply->payload_case() == ServerMqttResponse::kServerWake;
  if (!case_ok) {
    return {std::string(kBatchItemFailed), std::string(kBadAgentResponse)};
  }
  const auto &resp = is_sleep ? reply->server_sleep() : reply->server_wake();
  if (!net::mqtt::IsCommandResultAcceptable(
          static_cast<int32_t>(resp.status_code()))) {
    return {std::string(kBatchItemFailed),
            resp.message().empty() ? "命令执行失败" : resp.message()};
  }
  ItemOutcome outcome;
  outcome.state = resp.status_code() == net::mqtt::kCommandOk
                      ? std::string(kBatchItemSuccess)
                      : std::string(kBatchItemPartial);
  if (resp.message().empty()) {
    outcome.message = is_sleep ? "休眠成功" : "唤醒成功";
  } else {
    outcome.message = resp.message();
  }
  return outcome;
}

BatchJobExecutor::ItemOutcome BatchJobExecutor::RunAgentUpdateCommand(
    const BatchItemDoc &item, const BatchJobParams &params,
    const std::shared_ptr<std::atomic<bool>> &cancel_flag) {
  const std::string auth_json = RegistryClient::MakeGreenseerDockerAuthJson();
  ServerMqttRequest mqtt_request;
  auto *update = mqtt_request.mutable_update_agent();
  update->set_version(params.version);
  update->set_auth_json(
      crow::utility::base64encode(auth_json, auth_json.size()));
  // 启动配置按 item 快照（各服务器不同；空列表 = 该服务器继承旧配置）
  for (const auto &entry : item.env) {
    update->add_env(entry);
  }
  for (const auto &entry : item.entrypoint) {
    update->add_entrypoint(entry);
  }
  for (const auto &entry : item.volumes) {
    update->add_volumes(entry);
  }
  update->set_use_local_image(params.use_local_image);

  std::string error;
  auto reply = RequestCommandReply(item, mqtt_request, kAgentUpdateTimeout,
                                   cancel_flag, error);
  if (!reply) {
    return {std::string(kBatchItemFailed), error};
  }
  if (reply->payload_case() != ServerMqttResponse::kUpdateAgent) {
    return {std::string(kBatchItemFailed), std::string(kBadAgentResponse)};
  }
  const auto &update_result = reply->update_agent();
  if (update_result.http_response().status_code() != crow::status::OK) {
    return {std::string(kBatchItemFailed),
            update_result.http_response().message().empty()
                ? "agent更新失败"
                : update_result.http_response().message()};
  }
  const std::string config_snapshot = AgentConfigListsToJson(
      item.env, item.entrypoint, item.volumes, params.use_local_image);
  if (agent_update_dao_.Insert(item.target_id, params.version,
                               update_result.previous_version(),
                               config_snapshot)) {
    return {std::string(kBatchItemSuccess),
            update_result.http_response().message()};
  }
  LOG(ERROR) << "Agent updated but failed to save update record: "
             << item.target_id;
  return {std::string(kBatchItemSuccess), "更新已生效，但保存更新记录失败"};
}

bool BatchJobExecutor::PullNecessiImage(
    const std::string &site_id, const std::string &server_id,
    const BatchJobParams &params,
    const std::shared_ptr<std::atomic<bool>> &cancel_flag, std::string &error) {
  const std::string auth_json = RegistryClient::MakeDockerAuthJson();
  const std::string auth_base64 =
      crow::utility::base64encode(auth_json, auth_json.size());
  ServerMqttRequest mqtt_request;
  auto *pull = mqtt_request.mutable_pull_necessi_version();
  pull->set_version(params.version);
  pull->set_auth_json(auth_base64);
  pull->set_server_type(GetServerTypeById(server_id));

  auto reply = mqtt_client_.Request(site_id, server_id, mqtt_request,
                                    kPullTimeout, cancel_flag);
  if (!reply) {
    error = *cancel_flag ? "任务已取消" : "拉取镜像超时（目标可能离线/休眠）";
    return false;
  }
  if (reply->payload_case() == ServerMqttResponse::PAYLOAD_NOT_SET) {
    error = std::string(kCanceledMessage);
    return false;
  }
  if (reply->payload_case() != ServerMqttResponse::kPullNecessiVersion) {
    error = std::string(kBadAgentResponse);
    return false;
  }
  const auto &result = reply->pull_necessi_version();
  if (result.status_code() != crow::status::OK) {
    error = result.message().empty() ? "拉取镜像失败" : result.message();
    return false;
  }
  return true;
}

ServerType BatchJobExecutor::GetServerTypeById(const std::string &server_id) {
  ServerType server_type = SERVER_TYPE_NORMAL;
  ServerInfo server_info;
  if (server_dao_.GetById(server_id, server_info)) {
    server_type = server_info.type();
  } else {
    LOG(WARNING) << "GetServerTypeById: server not found, fallback to "
                 << "SERVER_TYPE_NORMAL: " << server_id;
  }
  return server_type;
}

}  // namespace greenseer
