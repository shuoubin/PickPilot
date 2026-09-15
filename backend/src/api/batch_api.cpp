#include "batch_api.hpp"

#include <absl/strings/numbers.h>
#include <crow/app.h>
#include <crow/common.h>
#include <crow/http_request.h>
#include <google/protobuf/empty.pb.h>

#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

#include "api/agent_update_util.hpp"
#include "api/site_access.hpp"
#include "auth/auth_context.hpp"
#include "batch/batch_job_executor.hpp"
#include "batch_http.pb.h"
#include "crow/http_response.h"
#include "db/batch_job_dao.hpp"
#include "db/server_dao.hpp"
#include "db/workstation_dao.hpp"
#include "http/proto_json.hpp"
#include "server_http.pb.h"
#include "server_mqtt.pb.h"
#include "validation/version_util.hpp"

namespace greenseer {

namespace {

// 对齐 server_api 的 CanAccessServer：非 admin 只能操作自己场地的服务器
bool CanAccessServer(const AuthContext &auth, const ServerInfo &server) {
  if (auth.IsAdmin()) {
    return true;
  }
  return auth.site_id.has_value() && *auth.site_id == server.site_id();
}

// 服务器存在性校验（语义对齐 server_api 的 ResolveServer，失败原因写入
// error；成功输出 ServerInfo）
bool ResolveServerItem(ServerDao &server_dao, const std::string &server_id,
                       ServerInfo &info, std::string &error) {
  if (server_id.empty()) {
    error = "字段id不能为空";
    return false;
  }
  if (!server_dao.GetById(server_id, info)) {
    error = "服务器不存在";
    return false;
  }
  return true;
}

}  // namespace

BatchApi::BatchApi(crow::SimpleApp &app, ProtoJsonResponder &responder,
                   BatchJobDao &batch_job_dao, WorkstationDao &workstation_dao,
                   ServerDao &server_dao, BatchJobExecutor &executor)
    : app_(app),
      responder_(responder),
      batch_job_dao_(batch_job_dao),
      workstation_dao_(workstation_dao),
      server_dao_(server_dao),
      executor_(executor) {}

crow::status BatchApi::SubmitContainerBatch(
    ServerMqttRequest::PayloadCase payload_case, const AuthContext &auth,
    const BatchContainerBatchHttpRequest &req, SubmitBatchHttpResponse &res) {
  if (req.items().empty()) {
    res.set_message("批量操作至少需要一个目标");
    return crow::status::BAD_REQUEST;
  }
  if (req.items_size() > kMaxItemsPerJob) {
    res.set_message("单次批量任务最多 500 项");
    return crow::status::BAD_REQUEST;
  }

  std::string_view type = kBatchTypeContainerStart;
  if (payload_case == ServerMqttRequest::kStopContainerMqtt) {
    type = kBatchTypeContainerStop;
  } else if (payload_case == ServerMqttRequest::kRestartContainerMqtt) {
    type = kBatchTypeContainerRestart;
  }

  // 逐项校验：无效项直接落库为 failed（带原因），有效项 pending 执行
  // （对齐 206 partial 先例："能做多少做多少"）
  std::unordered_set<std::string> seen;
  std::vector<BatchItemDoc> items;
  for (const auto &entry : req.items()) {
    BatchItemDoc item;
    item.target_id = entry.workstation_id();
    item.container_id = entry.container_id();
    if (!seen.insert(item.target_id).second) {
      continue;  // 重复选择去重
    }
    if (entry.workstation_id().empty()) {
      item.state = std::string(kBatchItemFailed);
      item.message = "字段workstation_id不能为空";
      items.push_back(std::move(item));
      continue;
    }
    if (entry.container_id().empty()) {
      item.state = std::string(kBatchItemFailed);
      item.message = "容器ID不能为空";
      items.push_back(std::move(item));
      continue;
    }
    WorkstationDao::WorkstationInfoDoc info;
    if (!workstation_dao_.Get(entry.workstation_id(), info)) {
      item.state = std::string(kBatchItemFailed);
      item.message = "工位不存在或尚未同步上云，请稍后重试";
      items.push_back(std::move(item));
      continue;
    }
    if (!CanAccessSite(auth, info.site_id)) {
      item.state = std::string(kBatchItemFailed);
      item.message = "无权访问该场地";
      items.push_back(std::move(item));
      continue;
    }
    item.target_name = info.name;
    item.site_id = info.site_id;
    item.state = std::string(kBatchItemPending);
    items.push_back(std::move(item));
  }
  return CreateBatchJob(auth, type, BatchJobParams{}, std::move(items), res);
}

crow::status BatchApi::SubmitNecessiBatch(
    const AuthContext &auth, const BatchNecessiUpdateHttpRequest &req,
    SubmitBatchHttpResponse &res) {
  if (req.version().empty()) {
    res.set_message("版本号不能为空");
    return crow::status::BAD_REQUEST;
  }
  if (!IsStringMatchVersionPattern(req.version())) {
    res.set_message("版本号格式无效");
    return crow::status::BAD_REQUEST;
  }
  // 对齐单条链路：远程拉镜像（is_local=false）仅管理员可下发
  if (!req.is_local() && !auth.IsAdmin()) {
    res.set_message("仅管理员可下发远程镜像拉取");
    return crow::status::FORBIDDEN;
  }
  if (req.items().empty()) {
    res.set_message("批量操作至少需要一个目标");
    return crow::status::BAD_REQUEST;
  }
  if (req.items_size() > kMaxItemsPerJob) {
    res.set_message("单次批量任务最多 500 项");
    return crow::status::BAD_REQUEST;
  }

  BatchJobParams params;
  params.version = req.version();
  params.is_local = req.is_local();

  std::unordered_set<std::string> seen;
  std::vector<BatchItemDoc> items;
  for (const auto &entry : req.items()) {
    BatchItemDoc item;
    item.target_id = entry.workstation_id();
    item.server_id = entry.server_id();
    if (!seen.insert(item.target_id).second) {
      continue;  // 重复选择去重
    }
    if (entry.workstation_id().empty()) {
      item.state = std::string(kBatchItemFailed);
      item.message = "字段workstation_id不能为空";
      items.push_back(std::move(item));
      continue;
    }
    WorkstationDao::WorkstationInfoDoc info;
    if (!workstation_dao_.Get(entry.workstation_id(), info)) {
      item.state = std::string(kBatchItemFailed);
      item.message = "工位不存在或尚未同步上云，请稍后重试";
      items.push_back(std::move(item));
      continue;
    }
    if (!CanAccessSite(auth, info.site_id)) {
      item.state = std::string(kBatchItemFailed);
      item.message = "无权访问该场地";
      items.push_back(std::move(item));
      continue;
    }
    ServerInfo server;
    std::string error;
    if (!ResolveServerItem(server_dao_, entry.server_id(), server, error)) {
      item.state = std::string(kBatchItemFailed);
      item.message = error;
      items.push_back(std::move(item));
      continue;
    }
    if (!CanAccessServer(auth, server)) {
      item.state = std::string(kBatchItemFailed);
      item.message = "无权访问该服务器";
      items.push_back(std::move(item));
      continue;
    }
    item.target_name = info.name;
    item.site_id = info.site_id;
    item.state = std::string(kBatchItemPending);
    items.push_back(std::move(item));
  }
  return CreateBatchJob(auth, kBatchTypeNecessiUpdate, params, std::move(items),
                        res);
}

crow::status BatchApi::SubmitServerBatch(
    ServerMqttRequest::PayloadCase payload_case, const AuthContext &auth,
    const BatchServerBatchHttpRequest &req, SubmitBatchHttpResponse &res) {
  if (req.items().empty()) {
    res.set_message("批量操作至少需要一个目标");
    return crow::status::BAD_REQUEST;
  }
  if (req.items_size() > kMaxItemsPerJob) {
    res.set_message("单次批量任务最多 500 项");
    return crow::status::BAD_REQUEST;
  }

  const std::string_view type = payload_case == ServerMqttRequest::kServerSleep
                                    ? kBatchTypeServerSleep
                                    : kBatchTypeServerWake;

  std::unordered_set<std::string> seen;
  std::vector<BatchItemDoc> items;
  for (const auto &entry : req.items()) {
    BatchItemDoc item;
    item.target_id = entry.server_id();
    if (!seen.insert(item.target_id).second) {
      continue;  // 重复选择去重
    }
    ServerInfo server;
    std::string error;
    if (!ResolveServerItem(server_dao_, entry.server_id(), server, error)) {
      item.state = std::string(kBatchItemFailed);
      item.message = error;
      items.push_back(std::move(item));
      continue;
    }
    item.target_name = server.name();
    item.site_id = server.site_id();
    item.state = std::string(kBatchItemPending);
    items.push_back(std::move(item));
  }
  return CreateBatchJob(auth, type, BatchJobParams{}, std::move(items), res);
}

crow::status BatchApi::SubmitAgentUpdateBatch(
    const AuthContext &auth, const BatchAgentUpdateHttpRequest &req,
    SubmitBatchHttpResponse &res) {
  if (req.version().empty()) {
    res.set_message("版本号不能为空");
    return crow::status::BAD_REQUEST;
  }
  if (!IsStringMatchVersionPattern(req.version())) {
    res.set_message("版本号格式无效");
    return crow::status::BAD_REQUEST;
  }
  if (req.items().empty()) {
    res.set_message("批量操作至少需要一个目标");
    return crow::status::BAD_REQUEST;
  }
  if (req.items_size() > kMaxItemsPerJob) {
    res.set_message("单次批量任务最多 500 项");
    return crow::status::BAD_REQUEST;
  }

  BatchJobParams params;
  params.version = req.version();
  params.use_local_image = req.use_local_image();

  // 各服务器的启动配置不同：逐 item 校验（无效项落库 failed 带原因，
  // 其余照常执行）并快照到 item
  std::unordered_set<std::string> seen;
  std::vector<BatchItemDoc> items;
  for (const auto &entry : req.items()) {
    BatchItemDoc item;
    item.target_id = entry.server_id();
    if (!seen.insert(item.target_id).second) {
      continue;  // 重复选择去重
    }
    ServerInfo server;
    std::string error;
    if (!ResolveServerItem(server_dao_, entry.server_id(), server, error)) {
      item.state = std::string(kBatchItemFailed);
      item.message = error;
      items.push_back(std::move(item));
      continue;
    }
    const std::string config_error =
        ValidateAgentConfigLists(entry.env(), entry.volumes());
    if (!config_error.empty()) {
      item.state = std::string(kBatchItemFailed);
      item.message = config_error;
      items.push_back(std::move(item));
      continue;
    }
    item.target_name = server.name();
    item.site_id = server.site_id();
    item.env.assign(entry.env().begin(), entry.env().end());
    item.entrypoint.assign(entry.entrypoint().begin(),
                           entry.entrypoint().end());
    item.volumes.assign(entry.volumes().begin(), entry.volumes().end());
    item.state = std::string(kBatchItemPending);
    items.push_back(std::move(item));
  }
  return CreateBatchJob(auth, kBatchTypeAgentUpdate, params, std::move(items),
                        res);
}

crow::status BatchApi::CreateBatchJob(const AuthContext &auth,
                                      std::string_view type,
                                      const BatchJobParams &params,
                                      std::vector<BatchItemDoc> items,
                                      SubmitBatchHttpResponse &res) {
  int32_t accepted = 0;
  int32_t rejected = 0;
  std::string first_error;
  std::unordered_set<std::string> site_ids;
  for (auto &item : items) {
    if (item.state == kBatchItemPending) {
      ++accepted;
      if (!item.site_id.empty()) {
        site_ids.insert(item.site_id);
      }
    } else {
      ++rejected;
      if (first_error.empty()) {
        first_error = item.message;
      }
    }
  }
  if (accepted == 0) {
    res.set_message(first_error.empty() ? "没有可执行的批量目标" : first_error);
    return crow::status::BAD_REQUEST;
  }

  BatchJobDoc job;
  job.creator = auth.user_id;
  job.creator_name = auth.username;
  job.type = std::string(type);
  job.state = std::string(kBatchJobPending);
  job.created_at = std::chrono::duration_cast<std::chrono::milliseconds>(
                       std::chrono::system_clock::now().time_since_epoch())
                       .count();
  job.site_ids.assign(site_ids.begin(), site_ids.end());
  job.params = params.ToJson();
  job.total_count = static_cast<int32_t>(items.size());
  job.failed_count = rejected;
  job.items = std::move(items);

  std::string job_id;
  if (!batch_job_dao_.Insert(job, job_id)) {
    res.set_message("创建批量任务失败");
    return crow::status::INTERNAL_SERVER_ERROR;
  }

  res.set_job_id(job_id);
  res.set_accepted_count(accepted);
  res.set_rejected_count(rejected);
  res.set_message("已创建批量任务");
  return crow::status::CREATED;
}

crow::status BatchApi::ListBatchJobs(const AuthContext &auth, int32_t page_size,
                                     int32_t page_offset,
                                     ListBatchJobsHttpResponse &res) {
  if (page_size <= 0 || page_size > 100) {
    res.set_message("page_size 必须在 1~100 之间");
    return crow::status::BAD_REQUEST;
  }
  if (page_offset < 0) {
    res.set_message("page_offset 不能为负");
    return crow::status::BAD_REQUEST;
  }
  if (!batch_job_dao_.List(auth, page_size, page_offset, res)) {
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  return crow::status::OK;
}

crow::status BatchApi::GetBatchJob(const AuthContext &auth,
                                   const std::string &job_id,
                                   GetBatchJobHttpResponse &res) {
  switch (batch_job_dao_.Get(job_id, auth, res)) {
    case BatchJobDao::GetResult::kOk:
      return crow::status::OK;
    case BatchJobDao::GetResult::kForbidden:
      res.set_message("无权访问该任务");
      return crow::status::FORBIDDEN;
    case BatchJobDao::GetResult::kNotFound:
    default:
      res.set_message("任务不存在");
      return crow::status::NOT_FOUND;
  }
}

crow::status BatchApi::CancelBatchJob(const AuthContext &auth,
                                      const std::string &job_id,
                                      BatchJobCancelHttpResponse &res) {
  std::string state;
  std::string creator;
  if (!batch_job_dao_.GetState(job_id, state, creator)) {
    res.set_message("任务不存在");
    return crow::status::NOT_FOUND;
  }
  const bool active = state == kBatchJobPending || state == kBatchJobRunning;
  if (!active) {
    res.set_message("任务已结束，无法终止");
    return crow::status::CONFLICT;
  }
  if (!auth.IsAdmin() && auth.user_id != creator) {
    res.set_message("仅管理员或任务创建者可终止任务");
    return crow::status::FORBIDDEN;
  }

  // 执行器侧先记取消请求（幂等，未认领/已认领均兜底），
  // 再原子取消仍为 pending 的任务（防与认领竞态）
  executor_.RequestCancel(job_id);
  if (state == kBatchJobPending) {
    batch_job_dao_.MarkCancelled(job_id);
  }
  res.set_message("任务已终止");
  return crow::status::OK;
}

void BatchApi::Register() {
  CROW_ROUTE((app_), "/api/batch/container/start")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedPostHandler<BatchContainerBatchHttpRequest,
                                        SubmitBatchHttpResponse>(
            responder_, req,
            [this](const AuthContext &auth,
                   const BatchContainerBatchHttpRequest &request,
                   SubmitBatchHttpResponse &response) {
              return SubmitContainerBatch(
                  ServerMqttRequest::kStartContainerMqtt, auth, request,
                  response);
            });
      });

  CROW_ROUTE((app_), "/api/batch/container/stop")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedPostHandler<BatchContainerBatchHttpRequest,
                                        SubmitBatchHttpResponse>(
            responder_, req,
            [this](const AuthContext &auth,
                   const BatchContainerBatchHttpRequest &request,
                   SubmitBatchHttpResponse &response) {
              return SubmitContainerBatch(ServerMqttRequest::kStopContainerMqtt,
                                          auth, request, response);
            });
      });

  CROW_ROUTE((app_), "/api/batch/container/restart")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedPostHandler<BatchContainerBatchHttpRequest,
                                        SubmitBatchHttpResponse>(
            responder_, req,
            [this](const AuthContext &auth,
                   const BatchContainerBatchHttpRequest &request,
                   SubmitBatchHttpResponse &response) {
              return SubmitContainerBatch(
                  ServerMqttRequest::kRestartContainerMqtt, auth, request,
                  response);
            });
      });

  CROW_ROUTE((app_), "/api/batch/necessi/update")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedPostHandler<BatchNecessiUpdateHttpRequest,
                                        SubmitBatchHttpResponse>(
            responder_, req,
            [this](const AuthContext &auth,
                   const BatchNecessiUpdateHttpRequest &request,
                   SubmitBatchHttpResponse &response) {
              return SubmitNecessiBatch(auth, request, response);
            });
      });

  CROW_ROUTE((app_), "/api/batch/server/sleep")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedAdminPostHandler<BatchServerBatchHttpRequest,
                                             SubmitBatchHttpResponse>(
            responder_, req,
            [this](const AuthContext &auth,
                   const BatchServerBatchHttpRequest &request,
                   SubmitBatchHttpResponse &response) {
              return SubmitServerBatch(ServerMqttRequest::kServerSleep, auth,
                                       request, response);
            });
      });

  CROW_ROUTE((app_), "/api/batch/server/wake")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedAdminPostHandler<BatchServerBatchHttpRequest,
                                             SubmitBatchHttpResponse>(
            responder_, req,
            [this](const AuthContext &auth,
                   const BatchServerBatchHttpRequest &request,
                   SubmitBatchHttpResponse &response) {
              return SubmitServerBatch(ServerMqttRequest::kServerWake, auth,
                                       request, response);
            });
      });

  CROW_ROUTE((app_), "/api/batch/server/agent/update")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedAdminPostHandler<BatchAgentUpdateHttpRequest,
                                             SubmitBatchHttpResponse>(
            responder_, req,
            [this](const AuthContext &auth,
                   const BatchAgentUpdateHttpRequest &request,
                   SubmitBatchHttpResponse &response) {
              return SubmitAgentUpdateBatch(auth, request, response);
            });
      });

  CROW_ROUTE((app_), "/api/batch/jobs")
      .methods("GET"_method)([this](const crow::request &req) {
        int32_t page_size = 50;
        int32_t page_offset = 0;
        if (const char *value = req.url_params.get("page_size");
            value != nullptr) {
          if (!absl::SimpleAtoi(value, &page_size)) {
            return crow::response(crow::status::BAD_REQUEST);
          }
        }
        if (const char *value = req.url_params.get("page_offset");
            value != nullptr) {
          if (!absl::SimpleAtoi(value, &page_offset)) {
            return crow::response(crow::status::BAD_REQUEST);
          }
        }
        return AuthenticatedGetHandler<ListBatchJobsHttpResponse>(
            responder_, req,
            [this, page_size, page_offset](
                const AuthContext &auth, ListBatchJobsHttpResponse &response) {
              return ListBatchJobs(auth, page_size, page_offset, response);
            });
      });

  CROW_ROUTE((app_), "/api/batch/jobs/<string>")
      .methods("GET"_method)(
          [this](const crow::request &req, const std::string &job_id) {
            return AuthenticatedGetHandler<GetBatchJobHttpResponse>(
                responder_, req,
                [this, &job_id](const AuthContext &auth,
                                GetBatchJobHttpResponse &response) {
                  return GetBatchJob(auth, job_id, response);
                });
          });

  CROW_ROUTE((app_), "/api/batch/jobs/<string>/cancel")
      .methods("POST"_method)(
          [this](const crow::request &req, const std::string &job_id) {
            return AuthenticatedPostHandler<google::protobuf::Empty,
                                            BatchJobCancelHttpResponse>(
                responder_, req,
                [this, &job_id](const AuthContext &auth,
                                const google::protobuf::Empty &,
                                BatchJobCancelHttpResponse &response) {
                  return CancelBatchJob(auth, job_id, response);
                });
          });
}

}  // namespace greenseer
