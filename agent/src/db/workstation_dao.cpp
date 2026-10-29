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
// mongocxx 公开类型别名声明在 -fwd.hpp、完整定义在主头，include-cleaner 会把
// 使用归属到 -fwd.hpp 并误判主头未使用（自相矛盾），此处保留主头并用 NOLINT
#include "mongocxx/exception/bulk_write_exception.hpp"  // NOLINT(misc-include-cleaner)
#include "mongocxx/exception/server_error_code.hpp"
#include "mongocxx/model/update_one-fwd.hpp"
#include "mongocxx/model/write-fwd.hpp"
#include "mongocxx/options/bulk_write-fwd.hpp"
#include "mongocxx/options/find-fwd.hpp"
#include "mongocxx/options/index.hpp"  // NOLINT(misc-include-cleaner)
#include "mongocxx/pool-fwd.hpp"
#include "time/timestamp.hpp"
#include "workstation_mqtt.pb.h"

using bsoncxx::builder::basic::array;
using bsoncxx::builder::basic::document;
using bsoncxx::builder::basic::kvp;
using bsoncxx::builder::basic::make_array;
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
constexpr std::string_view kKeyWorkstationLastVersion = "last_version";

constexpr std::string_view kKeyParamMgrNodeName = "node_name";
constexpr std::string_view kKeyParamMgrParamKey = "param_key";
constexpr std::string_view kKeyParamMgrParamType = "param_type";
constexpr std::string_view kKeyParamMgrParamValue = "param_value";
constexpr std::string_view kKeyParamMgrCanModify = "can_modify";
constexpr std::string_view kKeyParamMgrLastUpdate = "last_update";
constexpr std::string_view kKeyParamMgrDescription = "description";

}  // namespace

WorkstationDao::WorkstationDao(mongocxx::pool &pool) : pool_(pool) {
  try {
    auto client = pool_.acquire();
    auto cl_workstation_info = (*client)[kDbNecessi][kClWorkstationInfo];

    // (site_id, workstation_name) 部分唯一索引：场地内工位名唯一，软删除
    // tombstone（deleted=true）不占用名字；旧文档仅有 name 字段（无
    // workstation_name），排除在索引外，避免历史重复数据阻塞建索引。
    // 已有重复数据导致建索引失败时仅告警，插入前查重仍兜底（见 Create）
    // partial filter 必须先绑定到局部变量：options::index 仅持有 view，
    // 直接传临时 make_document 会在语句结束时悬垂。
    // partialFilterExpression 不支持 $ne/$exists:false（内部重写为 $not 被
    // 服务端拒绝），插入时显式写 deleted=false，用等值匹配排除 tombstone
    const auto partial_filter = make_document(
        kvp(kKeyWorkstationDeleted, false),
        kvp(kKeyWorkstationName, make_document(kvp("$exists", true))));
    // include-cleaner 对 mongocxx 别名头的误报（见文件头部注释）：
    // NOLINTNEXTLINE(misc-include-cleaner)
    mongocxx::options::index opts;
    opts.unique(true);
    opts.partial_filter_expression(partial_filter.view());
    cl_workstation_info.create_index(
        make_document(kvp(kKeyWorkstationSiteId, 1),
                      kvp(kKeyWorkstationName, 1)),
        opts);
  } catch (const std::exception &e) {
    LOG(ERROR) << "Create workstation unique index failed: " << e.what();
  }
}

WorkstationDao::CreateStatus WorkstationDao::Create(
    const CreateWorkstationMqttRequest &request, std::string &workstation_id) {
  try {
    auto client = pool_.acquire();
    auto cl_workstation_info = (*client)[kDbNecessi][kClWorkstationInfo];

    // 场地内工位名唯一（软删除 tombstone 不占用名字）：插入前查重快速失败；
    // 并发竞态由 (site_id, workstation_name) 部分唯一索引兜底。兼容旧数据：
    // 旧文档只有 name 字段（无 workstation_name），$or 同时覆盖两个字段
    const auto duplicate = cl_workstation_info.find_one(
        make_document(
            kvp(kKeyWorkstationSiteId, request.site_id()),
            kvp(kKeyWorkstationDeleted, make_document(kvp("$ne", true))),
            kvp("$or",
                make_array(
                    make_document(kvp(kKeyWorkstationName, request.name())),
                    make_document(
                        kvp(kKeyWorkstationName,
                            make_document(kvp("$exists", false))),
                        kvp(kKeyWorkstationNameOld, request.name())))))
            .view());
    if (duplicate) {
      LOG(WARNING) << "CreateWorkstation rejected: duplicate name "
                   << request.name() << " in site " << request.site_id();
      return CreateStatus::kDuplicateName;
    }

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
    // 显式写 deleted=false：部分唯一索引用等值匹配排除软删除 tombstone
    // （partialFilterExpression 不支持 $ne），见构造函数建索引处
    to_insert.append(kvp(kKeyWorkstationDeleted, false));
    to_insert.append(kvp(kKeyWorkstationEnvs, envs_builder.view()));
    if (request.has_description()) {
      to_insert.append(kvp(kKeyWorkstationDescription, request.description()));
    }

    auto result = cl_workstation_info.insert_one(to_insert.view());
    if (!result || result->result().inserted_count() == 0) {
      LOG(ERROR) << "Insert workstation failed: " << request.DebugString();
      return CreateStatus::kError;
    }
    return CreateStatus::kOk;
    // catch 按类型匹配需要主头完整定义，include-cleaner 归属 -fwd.hpp 误报：
    // NOLINTNEXTLINE(misc-include-cleaner)
  } catch (const mongocxx::bulk_write_exception &e) {
    // 并发创建同名工位：查重通过后由唯一索引兜底拒绝（E11000），同样映射为
    // 重复，避免误报成一般数据库错误
    if (e.code().category() == mongocxx::server_error_category() &&
        e.code().value() == 11000) {
      LOG(WARNING) << "CreateWorkstation rejected by unique index: duplicate "
                      "name "
                   << request.name() << " in site " << request.site_id();
      return CreateStatus::kDuplicateName;
    }
    LOG(ERROR) << "CreateWorkstation failed: " << e.what();
    return CreateStatus::kError;
  } catch (const std::exception &e) {
    LOG(ERROR) << "CreateWorkstation failed: " << e.what();
    return CreateStatus::kError;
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

bool WorkstationDao::GetLastVersion(const std::string &workstation_id,
                                    std::string &last_version) {
  last_version.clear();
  try {
    auto client = pool_.acquire();
    auto cl_workstation_info = (*client)[kDbNecessi][kClWorkstationInfo];

    mongocxx::options::find opts;
    opts.projection(make_document(kvp(kKeyWorkstationLastVersion, 1)));

    const auto doc = cl_workstation_info.find_one(
        make_document(kvp(kKeyId, bsoncxx::oid(workstation_id))).view(), opts);
    if (!doc) {
      return false;
    }
    const auto view = doc->view();
    auto iter = view.find(kKeyWorkstationLastVersion);
    if (iter != view.end() && iter->type() == bsoncxx::type::k_string) {
      last_version = std::string(iter->get_string().value);
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "GetLastVersion failed: " << e.what();
    return false;
  }
}

bool WorkstationDao::UpdateLastVersion(const std::string &workstation_id,
                                       const std::string &last_version) {
  if (workstation_id.empty() || last_version.empty()) {
    return false;
  }
  try {
    auto client = pool_.acquire();
    auto cl_workstation_info = (*client)[kDbNecessi][kClWorkstationInfo];

    const auto result = cl_workstation_info.update_one(
        make_document(kvp(kKeyId, bsoncxx::oid(workstation_id))).view(),
        make_document(kvp("$set", make_document(kvp(kKeyWorkstationLastVersion,
                                                    last_version))))
            .view());
    return result && result->matched_count() > 0;
  } catch (const std::exception &e) {
    LOG(ERROR) << "UpdateLastVersion failed: " << e.what();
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
