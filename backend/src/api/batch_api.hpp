#pragma once

#include <crow/app.h>

#include <string>
#include <string_view>
#include <vector>

#include "auth/auth_context.hpp"
#include "batch/batch_job_executor.hpp"
#include "batch_http.pb.h"
#include "db/batch_job_dao.hpp"
#include "db/server_dao.hpp"
#include "db/workstation_dao.hpp"
#include "http/proto_json.hpp"
#include "server_mqtt.pb.h"

namespace greenseer {

// 批量任务 HTTP API：提交即落库（异步执行由 BatchJobExecutor 认领），
// 列表/详情供前端任务面板轮询。鉴权逐项镜像单条命令规则：容器类任意
// 登录用户 + CanAccessSite，服务器类仅管理员，necessi 远程拉镜像仅管理员。
class BatchApi {
 public:
  BatchApi(crow::SimpleApp &app, ProtoJsonResponder &responder,
           BatchJobDao &batch_job_dao, WorkstationDao &workstation_dao,
           ServerDao &server_dao, BatchJobExecutor &executor);
  void Register();

 private:
  crow::status SubmitContainerBatch(ServerMqttRequest::PayloadCase payload_case,
                                    const AuthContext &auth,
                                    const BatchContainerBatchHttpRequest &req,
                                    SubmitBatchHttpResponse &res);
  crow::status SubmitNecessiBatch(const AuthContext &auth,
                                  const BatchNecessiUpdateHttpRequest &req,
                                  SubmitBatchHttpResponse &res);
  crow::status SubmitServerBatch(ServerMqttRequest::PayloadCase payload_case,
                                 const AuthContext &auth,
                                 const BatchServerBatchHttpRequest &req,
                                 SubmitBatchHttpResponse &res);
  crow::status SubmitAgentUpdateBatch(const AuthContext &auth,
                                      const BatchAgentUpdateHttpRequest &req,
                                      SubmitBatchHttpResponse &res);
  crow::status ListBatchJobs(const AuthContext &auth, int32_t page_size,
                             int32_t page_offset,
                             ListBatchJobsHttpResponse &res);
  crow::status GetBatchJob(const AuthContext &auth, const std::string &job_id,
                           GetBatchJobHttpResponse &res);
  // 终止任务：终态 → 409；非管理员且非创建者 → 403；pending 走 DAO
  // 原子取消，running 经 executor 取消旗标立即中止
  crow::status CancelBatchJob(const AuthContext &auth,
                              const std::string &job_id,
                              BatchJobCancelHttpResponse &res);

  // 共享：逐项校验已完成（无效项在 items 中即 failed 快照），落库任务 doc；
  // 全部无效 → 400（不创建任务）
  crow::status CreateBatchJob(const AuthContext &auth, std::string_view type,
                              const BatchJobParams &params,
                              std::vector<BatchItemDoc> items,
                              SubmitBatchHttpResponse &res);

  crow::SimpleApp &app_;
  ProtoJsonResponder &responder_;
  BatchJobDao &batch_job_dao_;
  WorkstationDao &workstation_dao_;
  ServerDao &server_dao_;
  BatchJobExecutor &executor_;

  static constexpr int32_t kMaxItemsPerJob = 500;
};

}  // namespace greenseer
