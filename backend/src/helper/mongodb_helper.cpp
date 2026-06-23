#include "mongodb_helper.hpp"

#include <chrono>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string_view>
#include <utility>

#include "absl/log/log.h"
#include "mongocxx/model/update_one.hpp"
#include "mongocxx/pipeline.hpp"
#include "util/timestamp.hpp"

using bsoncxx::builder::basic::array;
using bsoncxx::builder::basic::document;
using bsoncxx::builder::basic::kvp;
using bsoncxx::builder::basic::make_array;
using bsoncxx::builder::basic::make_document;

namespace greenseer {

constexpr std::string_view kDbGreenseer = "greenseer";
constexpr std::string_view kDbNecessi = "necessi";

constexpr std::string_view kClServerInfo = "server_info";
constexpr std::string_view kClWorkstationInfo = "workstation_info";
constexpr std::string_view kClWorkstationParameter = "params_manager";
constexpr std::string_view kClGrabDataDetail = "grab_data_detail";

constexpr std::string_view kKeyWorkstationId = "workstation_id";
constexpr std::string_view kKeyId = "_id";

constexpr std::string_view kKeyWorkstationName = "name";
constexpr std::string_view kKeyWorkstationVip = "vip";
constexpr std::string_view kKeyWorkstationSiteId = "site_id";
constexpr std::string_view kKeyWorkstationEnvs = "envs";
constexpr std::string_view kKeyWorkstationDescription = "description";
constexpr std::string_view kKeyWorkstationContainer = "container";

constexpr std::string_view kKeyContainerName = "name";
constexpr std::string_view kKeyContainerImage = "image";
constexpr std::string_view kKeyContainerStatus = "status";

constexpr std::string_view kKeyServerName = "name";
constexpr std::string_view kKeyServerDiskThresholdPercent =
    "disk_threshold_percent";
constexpr std::string_view kKeyServerDescription = "description";
constexpr std::string_view kKeyServerVip = "vip";

constexpr double kDefaultDiskThresholdPercent = 0.8;

constexpr std::string_view kKeyParamMgrNodeName = "node_name";
constexpr std::string_view kKeyParamMgrParamKey = "param_key";
constexpr std::string_view kKeyParamMgrParamType = "param_type";
constexpr std::string_view kKeyParamMgrParamValue = "param_value";
constexpr std::string_view kKeyParamMgrCanModify = "can_modify";
constexpr std::string_view kKeyParamMgrLastUpdate = "last_update";
constexpr std::string_view kKeyParamMgrDescription = "description";

//// 产量查询相关 ////

constexpr std::string_view kKeyGrabDataCurrentStampStr = "current_stamp_str";
constexpr std::string_view kKeyGrabDataCurrentStamp = "current_stamp";  // 纳秒
constexpr std::string_view kKeyGrabDataResult = "result";
constexpr std::string_view kKeyGrabDataResultType = "result_type";

constexpr std::string_view kMongoKeyGrabDataCurrentStampStr =
    "$current_stamp_str";
constexpr std::string_view kMongoKeyGrabDataResult = "$result";

constexpr std::string_view kResultRelease = "RELEASE";

constexpr std::string_view kRecordTypeGrab = "grab";
constexpr std::string_view kRecordTypeBoarding = "boarding";

constexpr std::string_view kDefaultDateFormat = "%Y-%m-%d_%H:%M:%S.%L";
constexpr int kMillisecondsPerMinute = 60 * 1000;

////            ////

namespace {
// 将protobuf的repeated string转换为bson的array
bsoncxx::builder::basic::array ConvertToBson(
    const google::protobuf::RepeatedPtrField<::std::string> &message) {
  auto array_builder = array{};
  for (const auto &ele : message) {
    array_builder.append(ele);
  }
  return array_builder;
}

void ApplyContainerSubdocument(const bsoncxx::document::view &container_view,
                               WorkstationContainerInfo *container) {
  auto iter = container_view.find(kKeyContainerName);
  if (iter != container_view.end()) {
    container->set_name(iter->get_string().value);
  }
  iter = container_view.find(kKeyContainerImage);
  if (iter != container_view.end()) {
    container->set_image(iter->get_string().value);
  }
  iter = container_view.find(kKeyContainerStatus);
  if (iter != container_view.end()) {
    container->set_status(static_cast<ContainerState>(iter->get_int32().value));
  }
}

void ParseWorkstationDocument(const bsoncxx::document::view &doc_view,
                              const std::string &workstation_id,
                              WorkstationInfo &info) {
  info.set_id(workstation_id);
  info.set_name(doc_view[kKeyWorkstationName].get_string().value);
  auto iter = doc_view.find(kKeyWorkstationSiteId);
  if (iter != doc_view.end()) {
    info.set_site_id(doc_view[kKeyWorkstationSiteId].get_string().value);
  }
  info.set_vip(doc_view[kKeyWorkstationVip].get_string().value);

  iter = doc_view.find(kKeyWorkstationEnvs);
  if (iter != doc_view.end() && iter->type() == bsoncxx::type::k_array) {
    for (const auto &env : iter->get_array().value) {
      info.add_envs(env.get_string().value);
    }
  }
  iter = doc_view.find(kKeyWorkstationDescription);
  if (iter != doc_view.end()) {
    info.set_description(iter->get_string().value);
  }
  iter = doc_view.find(kKeyWorkstationContainer);
  if (iter != doc_view.end() && iter->type() == bsoncxx::type::k_document) {
    ApplyContainerSubdocument(iter->get_document().view(),
                              info.mutable_container());
  }
}

double GetServerDiskThresholdFromDocument(bsoncxx::document::view doc) {
  double threshold = kDefaultDiskThresholdPercent;
  auto iter = doc.find(kKeyServerDiskThresholdPercent);
  if (iter != doc.end()) {
    if (iter->type() == bsoncxx::type::k_double) {
      threshold = iter->get_double();
    } else if (iter->type() == bsoncxx::type::k_int32) {
      threshold = static_cast<double>(iter->get_int32().value);
    }
  }
  return threshold;
}

}  // namespace

// 查询服务器列表
bool MongodbHelper::ListServers(GetServerResponse &response) {
  try {
    auto client = pool_.acquire();
    auto db_greenseer = (*client)[kDbGreenseer];
    auto cl_server_info = db_greenseer[kClServerInfo];

    auto cursor = cl_server_info.find({});
    for (const auto &doc : cursor) {
      auto *server = response.add_servers();
      server->set_id(doc[kKeyId].get_oid().value.to_string());
      server->set_name(doc[kKeyServerName].get_string());
      server->set_disk_threshold_percent(
          GetServerDiskThresholdFromDocument(doc));
      auto iter = doc.find(kKeyServerDescription);
      if (iter != doc.end()) {
        server->set_description(iter->get_string());
      }
      iter = doc.find(kKeyServerVip);
      if (iter != doc.end()) {
        server->set_vip(iter->get_string());
      }
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << e.what();
    return false;
  }
}

// 创建服务器
bool MongodbHelper::CreateServer(const CreateServerRequest &request,
                                 CreateServerResponse &response) {
  try {
    auto client = pool_.acquire();
    auto db_greenseer = (*client)[kDbGreenseer];
    auto cl_server_info = db_greenseer[kClServerInfo];

    document to_insert{};
    to_insert.append(kvp(kKeyServerName, request.name()));
    to_insert.append(kvp(kKeyServerVip, request.vip()));
    to_insert.append(
        kvp(kKeyServerDiskThresholdPercent, kDefaultDiskThresholdPercent));
    if (request.has_description()) {
      to_insert.append(kvp(kKeyServerDescription, request.description()));
    }
    auto result = cl_server_info.insert_one(to_insert.view());
    if (!result || result->result().inserted_count() == 0) {
      response.set_message("插入新服务器失败");
      LOG(ERROR) << "插入新服务器失败:" << request.DebugString();
      return false;
    }
    response.set_id(result->inserted_id().get_oid().value.to_string());
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << e.what();
    return false;
  }
}

bool MongodbHelper::UpdateServerVip(const ServerVipUpdate &update) {
  try {
    auto client = pool_.acquire();
    auto db_greenseer = (*client)[kDbGreenseer];
    auto cl_server_info = db_greenseer[kClServerInfo];
    auto filter = make_document(kvp(kKeyId, bsoncxx::oid(update.server_id)));
    auto update_doc = make_document(
        kvp("$set", make_document(kvp(kKeyServerVip, update.vip))));
    auto result = cl_server_info.update_one(filter.view(), update_doc.view());
    return result.has_value();
  } catch (const std::exception &e) {
    LOG(ERROR) << "更新服务器VIP失败: " << e.what();
    return false;
  }
}

bool MongodbHelper::GetServer(const std::string &server_id, ServerInfo &out) {
  try {
    auto client = pool_.acquire();
    auto db_greenseer = (*client)[kDbGreenseer];
    auto cl_server_info = db_greenseer[kClServerInfo];
    const auto doc = cl_server_info.find_one(
        make_document(kvp(kKeyId, bsoncxx::oid(server_id))).view());
    if (!doc) {
      return false;
    }
    const auto doc_view = doc->view();
    out.set_id(server_id);
    out.set_name(doc_view[kKeyServerName].get_string().value);
    out.set_vip(doc_view[kKeyServerVip].get_string().value);
    out.set_disk_threshold_percent(
        GetServerDiskThresholdFromDocument(doc_view));
    auto iter = doc_view.find(kKeyServerDescription);
    if (iter != doc_view.end()) {
      out.set_description(iter->get_string().value);
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << e.what();
    return false;
  }
}

bool MongodbHelper::UpdateServerDiskThreshold(const std::string &server_id,
                                              double threshold_percent) {
  try {
    auto client = pool_.acquire();
    auto db_greenseer = (*client)[kDbGreenseer];
    auto cl_server_info = db_greenseer[kClServerInfo];
    auto filter = make_document(kvp(kKeyId, bsoncxx::oid(server_id))).view();
    auto update = make_document(kvp(
        "$set",
        make_document(kvp(kKeyServerDiskThresholdPercent, threshold_percent))));
    auto result = cl_server_info.update_one(filter, update.view());
    return static_cast<bool>(result) && result->matched_count() != 0U;
  } catch (const std::exception &e) {
    LOG(ERROR) << e.what();
    return false;
  }
}

// 删除服务器
bool MongodbHelper::DeleteServer(const DeleteServerRequest &request,
                                 DeleteServerResponse &response) {
  try {
    auto client = pool_.acquire();
    auto db_greenseer = (*client)[kDbGreenseer];
    auto cl_server_info = db_greenseer[kClServerInfo];
    const auto &to_delete_id = request.id();

    auto deleted_doc = cl_server_info.find_one_and_delete(
        make_document(kvp(kKeyId, bsoncxx::oid(to_delete_id))).view());
    if (!deleted_doc) {
      response.set_message("服务器不存在");
      LOG(ERROR) << "服务器不存在:" << request.DebugString();
      return false;
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << e.what();
    return false;
  }
}

// 获取工作站信息
bool MongodbHelper::GetWorkstation(const std::string &workstation_id,
                                   WorkstationInfo &info) {
  try {
    auto client = pool_.acquire();
    auto db_greenseer = (*client)[kDbNecessi];
    auto cl_workstation_info = db_greenseer[kClWorkstationInfo];
    const auto doc = cl_workstation_info.find_one(
        make_document(kvp(kKeyId, bsoncxx::oid(workstation_id))).view());
    if (!doc) {
      return false;
    }
    ParseWorkstationDocument(doc->view(), workstation_id, info);
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << e.what();
    return false;
  }
}

// 查询工作站列表
bool MongodbHelper::ListWorkstations(GetWorkstationResponse &response) {
  try {
    auto client = pool_.acquire();
    auto db_greenseer = (*client)[kDbNecessi];
    auto cl_workstation_info = db_greenseer[kClWorkstationInfo];

    auto cursor = cl_workstation_info.find({});
    for (const auto &doc : cursor) {
      const std::string workstation_id =
          doc[kKeyId].get_oid().value.to_string();
      WorkstationInfo parsed;
      ParseWorkstationDocument(doc, workstation_id, parsed);
      *response.add_workstations() = std::move(parsed);
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << e.what();
    return false;
  }
}

// 创建工作站
bool MongodbHelper::CreateWorkstation(const CreateWorkstationRequest &request,
                                      CreateWorkstationResponse &response) {
  try {
    auto client = pool_.acquire();
    auto db_greenseer = (*client)[kDbNecessi];
    auto cl_workstation_info = db_greenseer[kClWorkstationInfo];

    auto envs_builder = array{};
    for (const auto &env : request.envs()) {
      envs_builder.append(env);
    }

    document to_insert{};
    to_insert.append(kvp(kKeyWorkstationName, request.name()));
    to_insert.append(kvp(kKeyWorkstationVip, request.vip()));
    to_insert.append(kvp(kKeyWorkstationSiteId, request.site_id()));
    to_insert.append(kvp(kKeyWorkstationEnvs, envs_builder.view()));
    if (request.has_description()) {
      to_insert.append(kvp(kKeyWorkstationDescription, request.description()));
    }
    auto result = cl_workstation_info.insert_one(to_insert.view());
    if (!result || result->result().inserted_count() == 0) {
      response.set_message("插入新工作站失败");
      LOG(ERROR) << "插入新工作站失败:" << request.DebugString();
      return false;
    }
    response.set_id(result->inserted_id().get_oid().value.to_string());
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << e.what();
    return false;
  }
}

// 删除工作站
bool MongodbHelper::DeleteWorkstation(const DeleteWorkstationRequest &request,
                                      DeleteWorkstationResponse &response) {
  try {
    auto client = pool_.acquire();
    auto db_greenseer = (*client)[kDbNecessi];
    auto cl_workstation_info = db_greenseer[kClWorkstationInfo];
    const auto &workstation_id = request.id();
    auto to_delete = make_document(kvp(kKeyId, bsoncxx::oid(workstation_id)));
    auto deleted_doc =
        cl_workstation_info.find_one_and_delete(to_delete.view());
    if (!deleted_doc) {
      response.set_message("工作站不存在");
      return false;
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << e.what();
    return false;
  }
}

int64_t MongodbHelper::CountContainersByWorkstationId(
    const std::string &workstation_id) {
  try {
    auto client = pool_.acquire();
    auto db_greenseer = (*client)[kDbNecessi];
    auto cl_workstation_info = db_greenseer[kClWorkstationInfo];
    auto filter = make_document(
        kvp(kKeyId, bsoncxx::oid(workstation_id)),
        kvp(kKeyWorkstationContainer, make_document(kvp("$exists", true))));
    return cl_workstation_info.count_documents(filter.view());
  } catch (const std::exception &e) {
    LOG(ERROR) << e.what();
    return -1;
  }
}

// 创建容器
bool MongodbHelper::CreateContainer(const CreateContainerRequest &request,
                                    CreateContainerResponse &response) {
  WorkstationContainerInfo container_info;
  container_info.set_name(request.name());
  container_info.set_image(request.image());
  container_info.set_status(CONTAINER_STATE_CREATED);
  if (!UpsertWorkstationContainer(request.workstation_id(), container_info)) {
    response.set_message("写入工位容器信息失败");
    return false;
  }
  return true;
}

// 删除容器
bool MongodbHelper::DeleteContainer(const DeleteContainerRequest &request,
                                    DeleteContainerResponse &response) {
  try {
    auto client = pool_.acquire();
    auto db_greenseer = (*client)[kDbNecessi];
    auto cl_workstation_info = db_greenseer[kClWorkstationInfo];
    const auto filter =
        make_document(kvp(kKeyId, bsoncxx::oid(request.workstation_id())));
    auto doc = cl_workstation_info.find_one(filter.view());
    if (!doc) {
      response.set_message("容器不存在");
      LOG(ERROR) << "工位不存在:" << request.DebugString();
      return false;
    }
    auto view = doc->view();
    auto it_container = view.find(kKeyWorkstationContainer);
    if (it_container == view.end() ||
        it_container->type() != bsoncxx::type::k_document) {
      response.set_message("容器不存在");
      return false;
    }
    auto container_view = it_container->get_document().view();
    std::string container_name;
    auto it_name = container_view.find(kKeyContainerName);
    if (it_name != container_view.end()) {
      container_name = std::string(it_name->get_string().value);
    }
    if (request.id() != container_name) {
      response.set_message("容器不存在");
      return false;
    }
    auto unset_update = make_document(
        kvp("$unset", make_document(kvp(kKeyWorkstationContainer, ""))));
    cl_workstation_info.update_one(filter.view(), unset_update.view());
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << e.what();
    return false;
  }
}

bool MongodbHelper::UpsertWorkstationContainer(
    const std::string &workstation_id,
    const WorkstationContainerInfo &container_info) {
  try {
    auto client = pool_.acquire();
    auto db_greenseer = (*client)[kDbNecessi];
    auto cl_workstation_info = db_greenseer[kClWorkstationInfo];
    auto filter = make_document(kvp(kKeyId, bsoncxx::oid(workstation_id)));
    auto update = make_document(kvp(
        "$set",
        make_document(kvp(
            kKeyWorkstationContainer,
            make_document(kvp(kKeyContainerName, container_info.name()),
                          kvp(kKeyContainerImage, container_info.image()),
                          kvp(kKeyContainerStatus,
                              static_cast<int>(container_info.status())))))));
    auto result = cl_workstation_info.update_one(filter.view(), update.view());
    return result && result->matched_count() > 0;
  } catch (const std::exception &e) {
    LOG(ERROR) << "更新工位容器信息失败: " << e.what();
    return false;
  }
}

bool MongodbHelper::DeleteWorkstationParameter(
    const std::string &workstation_id) {
  try {
    auto client = pool_.acquire();
    auto db_greenseer = (*client)[kDbNecessi];
    auto cl_workstation_parameter = db_greenseer[kClWorkstationParameter];

    auto result = cl_workstation_parameter.delete_many(
        make_document(kvp(kKeyWorkstationId, workstation_id)).view());
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << e.what();
    return false;
  }
}

bool MongodbHelper::UpsertWorkstationParameter(
    const std::string &workstation_id,
    const std::vector<Parameter> &parameters) {
  try {
    auto client = pool_.acquire();
    auto db_greenseer = (*client)[kDbNecessi];
    auto cl_workstation_parameter = db_greenseer[kClWorkstationParameter];

    // 获取当前时间字符串
    const std::string last_update_str = GetCurrentTimeString();

    // 准备批量写入操作列表
    std::vector<mongocxx::model::write> writes;
    for (const auto &param : parameters) {
      // 构建查询条件：workstation_id、node_name和param_key
      document filter{};
      filter.append(kvp(kKeyWorkstationId, workstation_id));
      filter.append(kvp(kKeyParamMgrNodeName, param.node_name));
      filter.append(kvp(kKeyParamMgrParamKey, param.param_key));

      // 构建更新文档，使用$set操作符
      document update_doc{};
      update_doc.append(kvp(kKeyWorkstationId, workstation_id));
      update_doc.append(kvp(kKeyParamMgrNodeName, param.node_name));
      update_doc.append(kvp(kKeyParamMgrParamKey, param.param_key));
      update_doc.append(
          kvp(kKeyParamMgrParamType, static_cast<int>(param.param_type)));
      update_doc.append(kvp(kKeyParamMgrParamValue, param.param_value));
      update_doc.append(kvp(kKeyParamMgrCanModify, param.can_modify));
      update_doc.append(kvp(kKeyParamMgrLastUpdate, last_update_str));
      update_doc.append(kvp(kKeyParamMgrDescription, param.description));

      document update{};
      update.append(kvp("$set", update_doc.extract()));

      // 创建update_one操作，使用upsert选项
      mongocxx::model::update_one update_op(filter.extract(), update.extract());
      update_op.upsert(true);
      writes.emplace_back(std::move(update_op));
    }

    // 批量执行所有写入操作
    if (!writes.empty()) {
      const mongocxx::options::bulk_write bulk_opts;
      cl_workstation_parameter.bulk_write(writes, bulk_opts);
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "更新工作站参数失败: " << e.what();
    return false;
  }
}

namespace {
bsoncxx::document::value GetQueryView() {
  // 查询 result_type 存在的记录
  auto filter_result_type = make_document(
      kvp(kKeyGrabDataResultType,
          make_document(
              kvp("$in", make_array(kRecordTypeGrab, kRecordTypeBoarding)))));
  // 查询 result_type 不存在的记录（兼容旧数据）
  auto result_type_not_exists =
      make_document(kvp(kKeyGrabDataResultType,
                        make_document(kvp("$eq", bsoncxx::types::b_null{}))));
  return make_document(
      kvp("$or", make_array(filter_result_type, result_type_not_exists)));
}
}  // namespace

bool MongodbHelper::GetProductionHourlyReports(
    const QueryProductionReportsRequest &request,
    ProductionReportsResponse &response) {
  try {
    if (request.workstation_id().empty()) {
      LOG(ERROR) << "工位ID不能为空";
      return false;
    }

    auto client = pool_.acquire();
    auto db_greenseer = (*client)[kDbNecessi];
    auto cl_production_reports = db_greenseer[kClGrabDataDetail];

    LOG(INFO) << "Time: " << request.start_time() << " - "
              << request.end_time();

    const auto filter = make_document(kvp(
        "$and",
        make_array(GetQueryView(),
                   make_document(
                       kvp(kKeyWorkstationId, request.workstation_id()),
                       kvp(kKeyGrabDataCurrentStampStr,
                           make_document(kvp("$gte", request.start_time()),
                                         kvp("$lte", request.end_time())))))));

    const auto group_expr = make_document(
        kvp("_id",
            make_document(
                kvp("day",
                    make_document(kvp(
                        "$substr",
                        make_array(kMongoKeyGrabDataCurrentStampStr, 0, 10)))),
                kvp("hour",
                    make_document(kvp(
                        "$substr",
                        make_array(kMongoKeyGrabDataCurrentStampStr, 11, 2)))),
                kvp("result", kMongoKeyGrabDataResult))),
        kvp("count", make_document(kvp("$sum", 1))));

    mongocxx::pipeline pipeline;
    pipeline.match(filter.view());
    pipeline.group(group_expr.view());

    auto cursor = cl_production_reports.aggregate(pipeline);
    for (const auto &doc : cursor) {
      const auto day = doc["_id"]["day"].get_string().value;
      const auto hour = doc["_id"]["hour"].get_string().value;
      const auto result = doc["_id"]["result"].get_string().value;
      const auto count = doc["count"].get_int32().value;

      auto *const metrics = response.add_metrics();
      metrics->set_day(day);
      metrics->set_hour(hour);
      metrics->set_result(result);
      metrics->set_count(count);
    }

    auto cl_workstation_info = db_greenseer[kClWorkstationInfo];
    const auto workstation_doc = cl_workstation_info.find_one(
        make_document(kvp(kKeyId, bsoncxx::oid(request.workstation_id()))));
    if (workstation_doc) {
      const auto view = workstation_doc->view();
      auto iter = view.find(kKeyWorkstationEnvs);
      if (iter == view.end()) {
        response.set_bottom_scan_pos("TAIL");
      } else {
        for (const auto &env : iter->get_array().value) {
          constexpr std::string_view kBottomScanKey = "BOTTOM_SCAN_POS=";
          const auto str = env.get_string().value;
          if (str.substr(0, kBottomScanKey.size()) == kBottomScanKey) {
            response.set_bottom_scan_pos(str.substr(kBottomScanKey.size()));
          }
        }
      }
    }

    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "查询生产数据失败: " << e.what();
    return false;
  }
}

const std::string kKeyReportStartTime = "start_time";
const std::string kKeyReportEndTime = "end_time";
const std::string kKeyReportSliceNumber = "slice_number";
const std::string kKeyReportReleaseCount = "release_count";

bool MongodbHelper::GetProductionPeakReports(
    const QueryProductionPeakRequest &request,
    ProductionPeakResponse &response) {
  try {
    if (request.workstation_id().empty()) {
      LOG(ERROR) << "工位ID不能为空";
      return false;
    }

    auto make_date_long = [](std::string_view time_str,
                             std::string_view format = kDefaultDateFormat) {
      return make_document(
          kvp("$toLong",
              make_document(kvp("$dateFromString",
                                make_document(kvp("dateString", time_str),
                                              kvp("format", format))))));
    };

    const auto interval =
        request.peak_interval_minutes() * kMillisecondsPerMinute;
    if (interval <= 0) {
      LOG(ERROR) << "无效的时间间隔: " << request.peak_interval_minutes();
      return false;
    }

    const auto start_ts = make_date_long(request.start_time());
    const auto end_ts = make_date_long(request.end_time());

    auto client = pool_.acquire();
    auto db_greenseer = (*client)[kDbNecessi];
    auto cl_grab_detail = db_greenseer[kClGrabDataDetail];

    auto ppl_match = make_document(kvp(
        "$and",
        make_array(
            GetQueryView(),
            make_document(kvp(kKeyGrabDataResult, kResultRelease)),
            make_document(kvp(kKeyGrabDataCurrentStampStr,
                              make_document(kvp("$gte", request.start_time()),
                                            kvp("$lte", request.end_time())))),
            make_document(kvp(kKeyWorkstationId, request.workstation_id())))));

    auto current_time_long = make_date_long(kMongoKeyGrabDataCurrentStampStr);
    auto ppl_add_fields_slice = make_document(kvp(
        kKeyReportSliceNumber,
        make_document(kvp(
            "$floor",
            make_document(kvp(
                "$divide",
                make_array(
                    make_document(kvp("$subtract",
                                      make_array(current_time_long, start_ts))),
                    interval)))))));

    auto ppl_group_slice = make_document(
        kvp("_id", "$" + kKeyReportSliceNumber),
        kvp(kKeyReportReleaseCount, make_document(kvp("$sum", 1))));

    auto sort_slice_desc = make_document(kvp(kKeyReportReleaseCount, -1));

    auto make_slice_start_ms_expr = [&start_ts, interval]() {
      return make_document(kvp(
          "$add", make_array(start_ts,
                             make_document(kvp(
                                 "$multiply", make_array("$_id", interval))))));
    };

    auto add_day_string_expr = make_document(kvp(
        "day_string",
        make_document(kvp(
            "$dateToString",
            make_document(
                kvp("format", "%Y-%m-%d"),
                kvp("date", make_document(kvp(
                                "$toDate", make_slice_start_ms_expr()))))))));

    auto ppl_group_daily_peak = make_document(
        kvp("_id", "$day_string"),
        kvp("peak_slice", make_document(kvp("$first", "$_id"))),
        kvp(kKeyReportReleaseCount,
            make_document(kvp("$first", "$" + kKeyReportReleaseCount))));

    auto sort_daily_asc = make_document(kvp("_id", 1));

    auto make_offset_expr = [interval](auto &&index) {
      return make_document(kvp("$multiply", make_array(index, interval)));
    };

    auto start_offset_expr = make_offset_expr("$peak_slice");
    auto end_offset_expr = make_offset_expr(
        make_document(kvp("$add", make_array("$peak_slice", 1))));

    auto make_time_expr = [start_ts](bsoncxx::document::view offset) {
      return make_document(kvp(
          "$dateToString",
          make_document(
              kvp("date",
                  make_document(kvp(
                      "$toDate", make_document(kvp(
                                     "$add", make_array(start_ts, offset)))))),
              kvp("format", "%Y-%m-%d_%H:%M"))));
    };

    auto add_st_fields_expr = make_document(
        kvp(kKeyReportStartTime, make_time_expr(start_offset_expr)),
        kvp(kKeyReportEndTime, make_time_expr(end_offset_expr)));

    mongocxx::pipeline pipeline;
    pipeline.match(ppl_match.view());
    pipeline.add_fields(ppl_add_fields_slice.view());

    pipeline.group(ppl_group_slice.view());
    pipeline.sort(sort_slice_desc.view());
    pipeline.add_fields(add_day_string_expr.view());
    pipeline.group(ppl_group_daily_peak.view());
    pipeline.sort(sort_daily_asc.view());
    pipeline.add_fields(add_st_fields_expr.view());

    auto cursor = cl_grab_detail.aggregate(pipeline);
    for (auto &&doc : cursor) {
      const int release_count = doc[kKeyReportReleaseCount].get_int32().value;
      auto *const item = response.add_peak();
      item->set_start_time(
          std::string(doc[kKeyReportStartTime].get_string().value));
      item->set_end_time(
          std::string(doc[kKeyReportEndTime].get_string().value));
      item->set_release_count(release_count);
      item->set_efficiency(release_count * 60.0 /
                           request.peak_interval_minutes());
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "查询生产数据失败: " << e.what();
    return false;
  }
}

}  // namespace greenseer
