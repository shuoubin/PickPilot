#include "workstation_dao.hpp"

#include <absl/log/log.h>

#include <bsoncxx/builder/basic/array.hpp>
#include <exception>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "bsoncxx/builder/basic/array-fwd.hpp"
#include "bsoncxx/builder/basic/document-fwd.hpp"
#include "bsoncxx/builder/basic/document.hpp"
#include "bsoncxx/oid-fwd.hpp"
#include "bsoncxx/types-fwd.hpp"
#include "mongocxx/model/update_one-fwd.hpp"
#include "mongocxx/model/write-fwd.hpp"
#include "mongocxx/options/bulk_write-fwd.hpp"
#include "mongocxx/options/find-fwd.hpp"
#include "mongocxx/pool-fwd.hpp"
#include "time/timestamp.hpp"
#include "workstation_mqtt.pb.h"

using bsoncxx::builder::basic::array;
using bsoncxx::builder::basic::document;
using bsoncxx::builder::basic::kvp;
using bsoncxx::builder::basic::make_document;

namespace greenseer {

namespace {

constexpr std::string_view kDbNecessi = "necessi";

constexpr std::string_view kClWorkstationInfo = "workstation_info";
constexpr std::string_view kClWorkstationParameter = "params_manager";

constexpr std::string_view kKeyId = "_id";
constexpr std::string_view kKeyWorkstationId = "workstation_id";
constexpr std::string_view kKeyWorkstationName = "workstation_name";
constexpr std::string_view kKeyWorkstationNameOld = "name";
constexpr std::string_view kKeyWorkstationVip = "vip";
constexpr std::string_view kKeyWorkstationSiteId = "site_id";
constexpr std::string_view kKeyWorkstationSiteName = "site_name";
constexpr std::string_view kKeyWorkstationEnvs = "envs";
constexpr std::string_view kKeyWorkstationDescription = "description";
constexpr std::string_view kKeyWorkstationDeleted = "deleted";

constexpr std::string_view kKeyParamMgrNodeName = "node_name";
constexpr std::string_view kKeyParamMgrParamKey = "param_key";
constexpr std::string_view kKeyParamMgrParamType = "param_type";
constexpr std::string_view kKeyParamMgrParamValue = "param_value";
constexpr std::string_view kKeyParamMgrCanModify = "can_modify";
constexpr std::string_view kKeyParamMgrLastUpdate = "last_update";
constexpr std::string_view kKeyParamMgrDescription = "description";

}  // namespace

WorkstationDao::WorkstationDao(mongocxx::pool &pool) : pool_(pool) {}

bool WorkstationDao::Create(const CreateWorkstationMqttRequest &request,
                            std::string &workstation_id) {
  try {
    auto client = pool_.acquire();
    auto cl_workstation_info = (*client)[kDbNecessi][kClWorkstationInfo];

    const bsoncxx::oid oid;
    workstation_id = oid.to_string();

    bsoncxx::builder::basic::array envs_builder;
    for (const auto &env : request.envs()) {
      envs_builder.append(env);
    }

    bsoncxx::builder::basic::document to_insert{};
    to_insert.append(kvp(kKeyId, oid));
    to_insert.append(kvp(kKeyWorkstationId, workstation_id));
    to_insert.append(kvp(kKeyWorkstationName, request.name()));
    to_insert.append(kvp(kKeyWorkstationNameOld, request.name()));
    to_insert.append(kvp(kKeyWorkstationVip, request.vip()));
    to_insert.append(kvp(kKeyWorkstationSiteId, request.site_id()));
    if (!request.site_name().empty()) {
      to_insert.append(kvp(kKeyWorkstationSiteName, request.site_name()));
    }
    to_insert.append(kvp(kKeyWorkstationEnvs, envs_builder.view()));
    if (request.has_description()) {
      to_insert.append(kvp(kKeyWorkstationDescription, request.description()));
    }

    auto result = cl_workstation_info.insert_one(to_insert.view());
    if (!result || result->result().inserted_count() == 0) {
      LOG(ERROR) << "Insert workstation failed: " << request.DebugString();
      return false;
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "CreateWorkstation failed: " << e.what();
    return false;
  }
}

bool WorkstationDao::Get(const std::string &workstation_id, std::string &name,
                         std::vector<std::string> &envs) {
  try {
    auto client = pool_.acquire();
    auto cl_workstation_info = (*client)[kDbNecessi][kClWorkstationInfo];

    const auto doc = cl_workstation_info.find_one(
        make_document(kvp(kKeyId, bsoncxx::oid(workstation_id))).view());
    if (!doc) {
      return false;
    }
    const auto view = doc->view();
    auto iter = view.find(kKeyWorkstationName);
    if (iter == view.end()) {
      iter = view.find(kKeyWorkstationNameOld);
    }
    if (iter == view.end() || iter->type() != bsoncxx::type::k_string) {
      return false;
    }
    name = std::string(iter->get_string().value);

    envs.clear();
    auto envs_iter = view.find(kKeyWorkstationEnvs);
    if (envs_iter != view.end() &&
        envs_iter->type() == bsoncxx::type::k_array) {
      for (const auto &env : envs_iter->get_array().value) {
        if (env.type() == bsoncxx::type::k_string) {
          envs.emplace_back(env.get_string().value);
        }
      }
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "GetWorkstation failed: " << e.what();
    return false;
  }
}

bool WorkstationDao::GetName(const std::string &workstation_id,
                             std::string &name) {
  std::vector<std::string> envs;
  return Get(workstation_id, name, envs);
}

bool WorkstationDao::Delete(const std::string &workstation_id) {
  try {
    auto client = pool_.acquire();
    auto cl_workstation_info = (*client)[kDbNecessi][kClWorkstationInfo];

    // 软删除：agent-mongodb-sync 不传播删除，云端依赖此 tombstone 过滤幽灵工位
    const auto result = cl_workstation_info.update_one(
        make_document(kvp(kKeyId, bsoncxx::oid(workstation_id))).view(),
        make_document(
            kvp("$set", make_document(kvp(kKeyWorkstationDeleted, true))))
            .view());
    return result && result->matched_count() > 0;
  } catch (const std::exception &e) {
    LOG(ERROR) << "DeleteWorkstation failed: " << e.what();
    return false;
  }
}

bool WorkstationDao::DeleteParameters(const std::string &workstation_id) {
  try {
    auto client = pool_.acquire();
    auto cl_workstation_parameter =
        (*client)[kDbNecessi][kClWorkstationParameter];
    cl_workstation_parameter.delete_many(
        make_document(kvp(kKeyWorkstationId, workstation_id)).view());
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "DeleteWorkstationParameters failed: " << e.what();
    return false;
  }
}

bool WorkstationDao::UpsertParameters(
    const std::string &workstation_id,
    const std::vector<WorkstationParameter> &parameters) {
  try {
    auto client = pool_.acquire();
    auto cl_workstation_parameter =
        (*client)[kDbNecessi][kClWorkstationParameter];

    const std::string last_update_str = GetCurrentTimeString();

    std::vector<mongocxx::model::write> writes;
    for (const auto &param : parameters) {
      bsoncxx::builder::basic::document filter{};
      filter.append(kvp(kKeyWorkstationId, workstation_id));
      filter.append(kvp(kKeyParamMgrNodeName, param.node_name));
      filter.append(kvp(kKeyParamMgrParamKey, param.param_key));

      bsoncxx::builder::basic::document update_doc{};
      update_doc.append(kvp(kKeyWorkstationId, workstation_id));
      update_doc.append(kvp(kKeyParamMgrNodeName, param.node_name));
      update_doc.append(kvp(kKeyParamMgrParamKey, param.param_key));
      update_doc.append(kvp(kKeyParamMgrParamType, param.param_type));
      update_doc.append(kvp(kKeyParamMgrParamValue, param.param_value));
      update_doc.append(kvp(kKeyParamMgrCanModify, param.can_modify));
      update_doc.append(kvp(kKeyParamMgrLastUpdate, last_update_str));
      update_doc.append(kvp(kKeyParamMgrDescription, param.description));

      bsoncxx::builder::basic::document update{};
      update.append(kvp("$set", update_doc.extract()));

      mongocxx::model::update_one update_op(filter.extract(), update.extract());
      update_op.upsert(true);
      writes.emplace_back(std::move(update_op));
    }

    if (!writes.empty()) {
      const mongocxx::options::bulk_write bulk_opts;
      cl_workstation_parameter.bulk_write(writes, bulk_opts);
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "UpsertWorkstationParameters failed: " << e.what();
    return false;
  }
}

bool WorkstationDao::ListWorkstationsByVip(const std::string &vip,
                                           const std::string &site_id,
                                           std::vector<std::string> &names) {
  try {
    auto client = pool_.acquire();
    auto cl_workstation_info = (*client)[kDbNecessi][kClWorkstationInfo];

    mongocxx::options::find opts;
    opts.projection(make_document(kvp(kKeyWorkstationName, 1),
                                  kvp(kKeyWorkstationNameOld, 1)));

    // {$ne: true} 同时匹配字段缺失与 false（Mongo 语义），一条过滤即排除
    // 软删除；site_id 限定本场地（vip 未来可能跨场地重复，避免误接管他场
    // 工位容器）
    auto cursor = cl_workstation_info.find(
        make_document(
            kvp(kKeyWorkstationVip, vip), kvp(kKeyWorkstationSiteId, site_id),
            kvp(kKeyWorkstationDeleted, make_document(kvp("$ne", true))))
            .view(),
        opts);

    names.clear();
    for (const auto &doc : cursor) {
      auto iter = doc.find(kKeyWorkstationName);
      if (iter == doc.end()) {
        iter = doc.find(kKeyWorkstationNameOld);  // 旧字段 name 回退，同 Get()
      }
      if (iter == doc.end() || iter->type() != bsoncxx::type::k_string) {
        continue;
      }
      names.emplace_back(iter->get_string().value);
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "ListWorkstationsByVip failed: " << e.what();
    return false;
  }
}

bool WorkstationDao::ListWorkstationIdsByVip(const std::string &vip,
                                             const std::string &site_id,
                                             std::vector<std::string> &ids) {
  try {
    auto client = pool_.acquire();
    auto cl_workstation_info = (*client)[kDbNecessi][kClWorkstationInfo];

    mongocxx::options::find opts;
    opts.projection(make_document(kvp(kKeyWorkstationId, 1)));

    // 过滤条件与 ListWorkstationsByVip 相同并加 site_id 限定本场地
    // （vip 未来可能跨场地重复，避免误订他场工位主题）：{$ne: true}
    // 同时匹配字段缺失与 false（Mongo 语义），一条过滤即排除软删除
    auto cursor = cl_workstation_info.find(
        make_document(
            kvp(kKeyWorkstationVip, vip), kvp(kKeyWorkstationSiteId, site_id),
            kvp(kKeyWorkstationDeleted, make_document(kvp("$ne", true))))
            .view(),
        opts);

    ids.clear();
    for (const auto &doc : cursor) {
      auto iter = doc.find(kKeyWorkstationId);
      if (iter == doc.end() || iter->type() != bsoncxx::type::k_string) {
        continue;
      }
      ids.emplace_back(iter->get_string().value);
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "ListWorkstationIdsByVip failed: " << e.what();
    return false;
  }
}

}  // namespace greenseer
