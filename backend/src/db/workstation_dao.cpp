#include "workstation_dao.hpp"

#include <absl/log/log.h>

#include <exception>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "bsoncxx/builder/basic/array-fwd.hpp"
#include "bsoncxx/builder/basic/document-fwd.hpp"
#include "bsoncxx/oid-fwd.hpp"
#include "bsoncxx/oid.hpp"
#include "bsoncxx/types-fwd.hpp"
#include "db/site_dao.hpp"
#include "mongocxx/pool-fwd.hpp"
#include "mongodb_constants.hpp"
#include "workstation_http.pb.h"

using bsoncxx::builder::basic::kvp;
using bsoncxx::builder::basic::make_document;

namespace greenseer {

namespace {

// 与 agent 侧 workstation_dao.cpp 的文档字段保持一致
constexpr std::string_view kKeyWorkstationName = "workstation_name";
constexpr std::string_view kKeyWorkstationNameOld = "name";
constexpr std::string_view kKeyWorkstationVip = "vip";
constexpr std::string_view kKeyWorkstationEnvs = "envs";
constexpr std::string_view kKeyWorkstationDescription = "description";
constexpr std::string_view kKeyWorkstationDeleted = "deleted";
constexpr std::string_view kKeyWorkstationId = "workstation_id";
constexpr std::string_view kKeyWorkstationLastVersion = "last_version";

}  // namespace

WorkstationDao::WorkstationDao(mongocxx::pool &pool, SiteDao &site_dao)
    : pool_(pool), site_dao_(site_dao) {}

bool WorkstationDao::List(ListWorkstationsHttpResponse &response,
                          std::optional<std::string_view> site_id) {
  try {
    auto client = pool_.acquire();
    auto cl_workstation_info = (*client)[kDbNecessi][kClWorkstationInfo];

    bsoncxx::builder::basic::document filter{};
    // deleted 缺失（旧文档）或非 true 均视为存活
    filter.append(kvp(kKeyWorkstationDeleted, make_document(kvp("$ne", true))));
    if (site_id.has_value() && !site_id->empty()) {
      filter.append(kvp(kKeySiteId, std::string(*site_id)));
    }

    auto cursor = cl_workstation_info.find(filter.view());
    for (const auto &doc : cursor) {
      auto *workstation = response.add_workstations();
      auto iter = doc.find(kKeyId);
      if (iter != doc.end()) {
        workstation->set_workstation_id(iter->get_oid().value.to_string());
      }
      iter = doc.find(kKeyWorkstationName);
      if (iter == doc.end() || iter->type() != bsoncxx::type::k_string) {
        iter = doc.find(kKeyWorkstationNameOld);
      }
      if (iter != doc.end() && iter->type() == bsoncxx::type::k_string) {
        workstation->set_name(iter->get_string().value);
      }
      iter = doc.find(kKeySiteId);
      if (iter != doc.end() && iter->type() == bsoncxx::type::k_string) {
        workstation->set_site_id(iter->get_string().value);
      }
      iter = doc.find(kKeySiteName);
      if (iter != doc.end() && iter->type() == bsoncxx::type::k_string) {
        workstation->set_site_name(iter->get_string().value);
      }
      iter = doc.find(kKeyWorkstationVip);
      if (iter != doc.end() && iter->type() == bsoncxx::type::k_string) {
        workstation->set_vip(iter->get_string().value);
      }
      iter = doc.find(kKeyWorkstationEnvs);
      if (iter != doc.end() && iter->type() == bsoncxx::type::k_array) {
        for (const auto &element : iter->get_array().value) {
          if (element.type() == bsoncxx::type::k_string) {
            workstation->add_envs(element.get_string().value);
          }
        }
      }
      iter = doc.find(kKeyWorkstationDescription);
      if (iter != doc.end() && iter->type() == bsoncxx::type::k_string) {
        workstation->set_description(iter->get_string().value);
      }
      iter = doc.find(kKeyWorkstationLastVersion);
      if (iter != doc.end() && iter->type() == bsoncxx::type::k_string) {
        workstation->set_last_version(iter->get_string().value);
      }
    }
    // site_name 从 site_info join 填充（旧快照仅在查不到时兜底）
    const auto site_names = site_dao_.GetSiteNameMap();
    FillSiteNamesFromMap(response.mutable_workstations(), site_names);
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "ListWorkstations failed: " << e.what();
    return false;
  }
}

bool WorkstationDao::ListWorkstationNamesByVips(
    const std::vector<std::string> &vips, const std::string &site_id,
    std::vector<std::string> &names) {
  try {
    auto client = pool_.acquire();
    auto cl_workstation_info = (*client)[kDbNecessi][kClWorkstationInfo];

    bsoncxx::builder::basic::array vips_array{};
    for (const auto &vip : vips) {
      vips_array.append(vip);
    }

    // 过滤与 agent 侧 ListWorkstationsByVip 一致（$in 批量 vip +
    // site_id 限定本场地 + {$ne: true} 排除软删除）
    auto docs = cl_workstation_info.find(
        make_document(
            kvp(kKeyWorkstationVip,
                make_document(kvp("$in", vips_array.extract()))),
            kvp(kKeySiteId, site_id),
            kvp(kKeyWorkstationDeleted, make_document(kvp("$ne", true))))
            .view());

    names.clear();
    for (const auto &doc : docs) {
      auto iter = doc.find(kKeyWorkstationName);
      if (iter == doc.end() || iter->type() != bsoncxx::type::k_string) {
        iter = doc.find(kKeyWorkstationNameOld);  // 旧字段 name 回退，同 List()
      }
      if (iter == doc.end() || iter->type() != bsoncxx::type::k_string) {
        continue;
      }
      names.emplace_back(iter->get_string().value);
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "ListWorkstationNamesByVips failed: " << e.what();
    return false;
  }
}

bool WorkstationDao::Get(const std::string &workstation_id,
                         WorkstationInfoDoc &info) {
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
    if (iter == view.end() || iter->type() != bsoncxx::type::k_string) {
      iter = view.find(kKeyWorkstationNameOld);
    }
    if (iter != view.end() && iter->type() == bsoncxx::type::k_string) {
      info.name = std::string(iter->get_string().value);
    }
    iter = view.find(kKeySiteId);
    if (iter != view.end() && iter->type() == bsoncxx::type::k_string) {
      info.site_id = std::string(iter->get_string().value);
    }
    iter = view.find(kKeyWorkstationVip);
    if (iter != view.end() && iter->type() == bsoncxx::type::k_string) {
      info.vip = std::string(iter->get_string().value);
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "GetWorkstation failed: " << e.what();
    return false;
  }
}

}  // namespace greenseer
