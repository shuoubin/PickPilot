#include "workstation_dao.hpp"

#include <absl/log/log.h>

#include <exception>
#include <optional>
#include <string>
#include <string_view>

#include "bsoncxx/builder/basic/document-fwd.hpp"
#include "bsoncxx/types-fwd.hpp"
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

}  // namespace

WorkstationDao::WorkstationDao(mongocxx::pool &pool) : pool_(pool) {}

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
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "ListWorkstations failed: " << e.what();
    return false;
  }
}

}  // namespace greenseer
