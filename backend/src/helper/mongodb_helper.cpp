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

const std::string kDbGreenseer = "greenseer";
const std::string kDbNecessi = "necessi";

const std::string kClServerInfo = "server_info";
const std::string kClWorkstationInfo = "workstation_info";
const std::string kClWorkstationParameter = "params_manager";
const std::string kClGrabDataDetail = "grab_data_detail";

const std::string kKeyWorkstationId = "workstation_id";

const std::string kKeyId = "_id";
const std::string kKeyName = "name";
const std::string kKeyIp = "ip";
const std::string kKeyVip = "vip";
const std::string kKeyPort = "port";
const std::string kKeyDescription = "description";
const std::string kKeyDiskThresholdPercent = "disk_threshold_percent";

constexpr double kDefaultDiskThresholdPercent = 0.8;

const std::string kKeyVport = "vport";
const std::string kKeyEnvs = "envs";
const std::string kKeyAppLink = "app_link";

const std::string kKeyContainerName = "name";
const std::string kKeyContainerImage = "image";
const std::string kKeyContainerStatus = "status";
const std::string kKeyContainer = "container";

const std::string kKeyNodeName = "node_name";
const std::string kKeyParamKey = "param_key";
const std::string kKeyParamType = "param_type";
const std::string kKeyParamValue = "param_value";
const std::string kKeyCanModify = "can_modify";
const std::string kKeyLastUpdate = "last_update";

const std::string kKeyCurrentStampStr = "current_stamp_str";
const std::string kKeyCurrentStamp = "current_stamp";  // 纳秒
const std::string kKeyResult = "result";
const std::string kKeyResultType = "result_type";
const std::string kKeyBottomScanPos = "bottom_scan_pos";

const std::string kKeyStartTime = "start_time";
const std::string kKeyEndTime = "end_time";
const std::string kKeySliceNumber = "slice_number";
const std::string kKeyReleaseCount = "release_count";

const std::string kResultRelease = "RELEASE";

const std::string kRecordTypeGrab = "grab";
const std::string kRecordTypeBoarding = "boarding";

const std::string kDefaultDateFormat = "%Y-%m-%d_%H:%M:%S.%L";
const int kMillisecondsPerMinute = 60 * 1000;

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
  auto it_name = container_view.find(kKeyContainerName);
  if (it_name != container_view.end()) {
    container->set_name(it_name->get_string().value);
  }
  auto it_image = container_view.find(kKeyContainerImage);
  if (it_image != container_view.end()) {
    container->set_image(it_image->get_string().value);
  }
  auto it_status = container_view.find(kKeyContainerStatus);
  if (it_status != container_view.end()) {
    container->set_status(
        static_cast<ContainerState>(it_status->get_int32().value));
  }
}

// 解析工位文档；缺少 vip/vport 时返回 false（旧数据需先迁移）。
bool ParseWorkstationDocument(const bsoncxx::document::view &doc_view,
                              const std::string &workstation_id,
                              WorkstationInfo &info) {
  auto it_vip = doc_view.find(kKeyVip);
  auto it_vport = doc_view.find(kKeyVport);
  if (it_vip == doc_view.end() || it_vport == doc_view.end()) {
    return false;
  }

  info.set_id(workstation_id);
  info.set_name(doc_view[kKeyName].get_string().value);
  info.set_vip(it_vip->get_string().value);
  info.set_vport(it_vport->get_int32().value);
  info.set_app_link(doc_view[kKeyAppLink].get_string().value);

  auto it_envs = doc_view.find(kKeyEnvs);
  if (it_envs != doc_view.end() && it_envs->type() == bsoncxx::type::k_array) {
    for (const auto &env : it_envs->get_array().value) {
      info.add_envs(env.get_string().value);
    }
  }
  auto it_desc = doc_view.find(kKeyDescription);
  if (it_desc != doc_view.end()) {
    info.set_description(it_desc->get_string().value);
  }
  auto it_container = doc_view.find(kKeyContainer);
  if (it_container != doc_view.end() &&
      it_container->type() == bsoncxx::type::k_document) {
    ApplyContainerSubdocument(it_container->get_document().view(),
                              info.mutable_container());
  }
  return true;
}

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
      server->set_name(doc[kKeyName].get_string());
      server->set_ip(doc[kKeyIp].get_string());
      server->set_port(doc[kKeyPort].get_int32());
      auto it_vip = doc.find(kKeyVip);
      if (it_vip != doc.end()) {
        server->set_vip(it_vip->get_string().value);
      }
      auto it_dscp = doc.find(kKeyDescription);
      if (it_dscp != doc.end()) {
        server->set_description(it_dscp->get_string());
      }
      double threshold = kDefaultDiskThresholdPercent;
      auto it_th = doc.find(kKeyDiskThresholdPercent);
      if (it_th != doc.end()) {
        if (it_th->type() == bsoncxx::type::k_double) {
          threshold = it_th->get_double();
        } else if (it_th->type() == bsoncxx::type::k_int32) {
          threshold = static_cast<double>(it_th->get_int32().value);
        }
      }
      server->set_disk_threshold_percent(threshold);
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
    to_insert.append(kvp(kKeyName, request.name()));
    to_insert.append(kvp(kKeyIp, request.ip()));
    to_insert.append(kvp(kKeyPort, request.port()));
    to_insert.append(
        kvp(kKeyDiskThresholdPercent, kDefaultDiskThresholdPercent));
    if (request.has_description()) {
      to_insert.append(kvp(kKeyDescription, request.description()));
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
    auto update_doc =
        make_document(kvp("$set", make_document(kvp(kKeyVip, update.vip))));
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
    out.set_name(doc_view[kKeyName].get_string().value);
    out.set_ip(doc_view[kKeyIp].get_string().value);
    out.set_port(doc_view[kKeyPort].get_int32());
    auto it_vip = doc_view.find(kKeyVip);
    if (it_vip != doc_view.end()) {
      out.set_vip(it_vip->get_string().value);
    }
    auto it_dscp = doc_view.find(kKeyDescription);
    if (it_dscp != doc_view.end()) {
      out.set_description(it_dscp->get_string().value);
    }
    double threshold = kDefaultDiskThresholdPercent;
    auto it_th = doc_view.find(kKeyDiskThresholdPercent);
    if (it_th != doc_view.end()) {
      if (it_th->type() == bsoncxx::type::k_double) {
        threshold = it_th->get_double();
      } else if (it_th->type() == bsoncxx::type::k_int32) {
        threshold = static_cast<double>(it_th->get_int32().value);
      }
    }
    out.set_disk_threshold_percent(threshold);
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
    auto update = make_document(
        kvp("$set",
            make_document(kvp(kKeyDiskThresholdPercent, threshold_percent))));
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
    if (!ParseWorkstationDocument(doc->view(), workstation_id, info)) {
      LOG(WARNING) << "工位缺少 vip/vport，请先执行迁移: " << workstation_id;
      return false;
    }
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
      if (!ParseWorkstationDocument(doc, workstation_id, parsed)) {
        LOG(WARNING) << "跳过未迁移工位(缺少 vip/vport): " << workstation_id;
        continue;
      }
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
    to_insert.append(kvp(kKeyName, request.name()));
    to_insert.append(kvp(kKeyAppLink, request.app_link()));
    to_insert.append(kvp(kKeyEnvs, envs_builder.view()));
    to_insert.append(kvp(kKeyVip, request.vip()));
    to_insert.append(kvp(kKeyVport, request.vport()));
    if (request.has_description()) {
      to_insert.append(kvp(kKeyDescription, request.description()));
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
    auto filter =
        make_document(kvp(kKeyId, bsoncxx::oid(workstation_id)),
                      kvp(kKeyContainer, make_document(kvp("$exists", true))));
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
    auto db_necessi = (*client)[kDbNecessi];
    auto cl_workstation_info = db_necessi[kClWorkstationInfo];
    const auto filter =
        make_document(kvp(kKeyId, bsoncxx::oid(request.workstation_id())));
    auto doc = cl_workstation_info.find_one(filter.view());
    if (!doc) {
      response.set_message("容器不存在");
      LOG(ERROR) << "工位不存在:" << request.DebugString();
      return false;
    }
    auto view = doc->view();
    auto it_container = view.find(kKeyContainer);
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
    auto unset_update =
        make_document(kvp("$unset", make_document(kvp(kKeyContainer, ""))));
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
            kKeyContainer,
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
      filter.append(kvp(kKeyNodeName, param.node_name));
      filter.append(kvp(kKeyParamKey, param.param_key));

      // 构建更新文档，使用$set操作符
      document update_doc{};
      update_doc.append(kvp(kKeyWorkstationId, workstation_id));
      update_doc.append(kvp(kKeyNodeName, param.node_name));
      update_doc.append(kvp(kKeyParamKey, param.param_key));
      update_doc.append(kvp(kKeyParamType, static_cast<int>(param.param_type)));
      update_doc.append(kvp(kKeyParamValue, param.param_value));
      update_doc.append(kvp(kKeyCanModify, param.can_modify));
      update_doc.append(kvp(kKeyLastUpdate, last_update_str));
      update_doc.append(kvp(kKeyDescription, param.description));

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

bsoncxx::document::value GetQueryView() {
  // 查询 result_type 存在的记录
  auto filter_result_type = make_document(
      kvp(kKeyResultType,
          make_document(
              kvp("$in", make_array(kRecordTypeGrab, kRecordTypeBoarding)))));
  // 查询 result_type 不存在的记录（兼容旧数据）
  auto result_type_not_exists = make_document(
      kvp(kKeyResultType, make_document(kvp("$eq", bsoncxx::types::b_null{}))));
  return make_document(
      kvp("$or", make_array(filter_result_type, result_type_not_exists)));
}

bool MongodbHelper::GetProductionHourlyReports(
    const QueryProductionReportsRequest &request,
    ProductionReportsResponse &response) {
  try {
    if (request.workstation_id().empty()) {
      LOG(ERROR) << "工位ID不能为空";
      return false;
    }

    const int64_t start_ts =
        TimeStringToUnixTimestamp(request.start_time(), true);
    const int64_t end_ts = TimeStringToUnixTimestamp(request.end_time(), true);
    if (start_ts < 0 || end_ts < 0) {
      LOG(ERROR) << "无效的时间格式: " << request.start_time() << " - "
                 << request.end_time();
      return false;
    }

    auto client = pool_.acquire();
    auto db_necessi = (*client)[kDbNecessi];
    auto cl_production_reports = db_necessi[kClGrabDataDetail];

    LOG(INFO) << "Time: " << request.start_time() << " - "
              << request.end_time();

    const auto filter = make_document(kvp(
        "$and", make_array(GetQueryView(),
                           make_document(
                               kvp(kKeyWorkstationId, request.workstation_id()),
                               kvp(kKeyCurrentStamp,
                                   make_document(kvp("$gte", start_ts),
                                                 kvp("$lte", end_ts)))))));

    const auto group_expr = make_document(
        kvp("_id",
            make_document(
                kvp("day", make_document(kvp(
                               "$substr",
                               make_array("$" + kKeyCurrentStampStr, 0, 10)))),
                kvp("hour", make_document(kvp(
                                "$substr",
                                make_array("$" + kKeyCurrentStampStr, 11, 2)))),
                kvp("result", "$" + kKeyResult))),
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

    auto cl_workstation_info = db_necessi[kClWorkstationInfo];
    const auto workstation_doc = cl_workstation_info.find_one(
        make_document(kvp(kKeyId, bsoncxx::oid(request.workstation_id()))));
    if (workstation_doc) {
      auto view = workstation_doc->view();
      auto it_bottom_scan_pos = view.find(kKeyBottomScanPos);
      if (it_bottom_scan_pos == view.end()) {
        response.set_bottom_scan_pos("TAIL");
      } else {
        response.set_bottom_scan_pos(it_bottom_scan_pos->get_string().value);
      }
    }

    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "查询生产数据失败: " << e.what();
    return false;
  }
}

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
    auto db_necessi = (*client)[kDbNecessi];
    auto cl_grab_detail = db_necessi[kClGrabDataDetail];

    auto ppl_match = make_document(kvp(
        "$and",
        make_array(
            GetQueryView(), make_document(kvp(kKeyResult, kResultRelease)),
            make_document(kvp(kKeyCurrentStampStr,
                              make_document(kvp("$gte", request.start_time()),
                                            kvp("$lte", request.end_time())))),
            make_document(kvp(kKeyWorkstationId, request.workstation_id())))));

    auto current_time_long = make_date_long("$" + kKeyCurrentStampStr);
    auto ppl_add_fields_slice = make_document(kvp(
        kKeySliceNumber,
        make_document(kvp(
            "$floor",
            make_document(kvp(
                "$divide",
                make_array(
                    make_document(kvp("$subtract",
                                      make_array(current_time_long, start_ts))),
                    interval)))))));

    auto ppl_group_slice =
        make_document(kvp("_id", "$" + kKeySliceNumber),
                      kvp(kKeyReleaseCount, make_document(kvp("$sum", 1))));

    auto sort_slice_desc = make_document(kvp(kKeyReleaseCount, -1));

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
        kvp(kKeyReleaseCount,
            make_document(kvp("$first", "$" + kKeyReleaseCount))));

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

    auto add_st_fields_expr =
        make_document(kvp(kKeyStartTime, make_time_expr(start_offset_expr)),
                      kvp(kKeyEndTime, make_time_expr(end_offset_expr)));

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
      const int release_count = doc[kKeyReleaseCount].get_int32().value;
      auto *const item = response.add_peak();
      item->set_start_time(std::string(doc[kKeyStartTime].get_string().value));
      item->set_end_time(std::string(doc[kKeyEndTime].get_string().value));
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
