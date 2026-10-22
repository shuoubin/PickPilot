#include "site_dao.hpp"

#include <absl/log/log.h>

#include <cstdint>
#include <exception>
#include <map>
#include <optional>
#include <string>
#include <string_view>

#include "bsoncxx/builder/basic/document-fwd.hpp"
#include "bsoncxx/document/view_or_value.hpp"
#include "bsoncxx/oid-fwd.hpp"
#include "bsoncxx/types-fwd.hpp"
#include "bsoncxx/types.hpp"
#include "mongocxx/pool-fwd.hpp"
#include "mongodb_constants.hpp"
#include "site_http.pb.h"
#include "time/timestamp.hpp"

using bsoncxx::builder::basic::kvp;
using bsoncxx::builder::basic::make_document;

namespace greenseer {

namespace {

constexpr std::string_view kKeySiteCustomerId = "customer_id";
constexpr std::string_view kKeySiteCountry = "country";
constexpr std::string_view kKeySiteRegion = "region";
constexpr std::string_view kKeySiteUpdatedAt = "updated_at";
constexpr std::string_view kKeySiteIsProduction = "is_production";

}  // namespace

SiteDao::SiteDao(mongocxx::pool &pool) : pool_(pool) {}

bool SiteDao::List(ListSiteHttpResponse &response,
                   std::optional<std::string_view> site_id) {
  try {
    auto client = pool_.acquire();
    auto cl_site_info = (*client)[kDbNecessi][kClSiteInfo];

    bsoncxx::document::view_or_value filter = {};
    bsoncxx::builder::basic::document site_filter{};
    if (site_id.has_value() && !site_id->empty()) {
      site_filter.append(kvp(kKeyId, bsoncxx::oid(std::string(*site_id))));
      filter = site_filter.view();
    }

    auto cursor = cl_site_info.find(filter);
    for (const auto &doc : cursor) {
      auto *site = response.add_sites();
      site->set_id(doc[kKeyId].get_oid().value.to_string());
      auto iter = doc.find(kKeySiteCustomerId);
      if (iter != doc.end()) {
        site->set_customer_id(iter->get_string().value);
      }
      iter = doc.find(kKeySiteCountry);
      if (iter != doc.end()) {
        site->set_country(iter->get_string().value);
      }
      iter = doc.find(kKeySiteRegion);
      if (iter != doc.end()) {
        site->set_region(iter->get_string().value);
      }
      iter = doc.find(kKeySiteName);
      if (iter != doc.end()) {
        site->set_site_name(iter->get_string().value);
      }
      iter = doc.find(kKeySiteUpdatedAt);
      if (iter != doc.end()) {
        site->set_updated_at(iter->get_string().value);
      }
      iter = doc.find(kKeySiteIsProduction);
      // 缺省（老数据无该字段）默认生产环境
      site->set_is_production(iter == doc.end() ||
                              iter->type() != bsoncxx::type::k_bool ||
                              iter->get_bool().value);
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "ListSites failed: " << e.what();
    return false;
  }
}

bool SiteDao::Create(const CreateSiteHttpRequest &request,
                     CreateSiteHttpResponse &response) {
  try {
    auto client = pool_.acquire();
    auto cl_site_info = (*client)[kDbNecessi][kClSiteInfo];

    const auto existing = cl_site_info.find_one(
        make_document(kvp(kKeySiteName, request.site_name())));
    if (existing) {
      response.set_message("场地名称已存在");
      return false;
    }

    bsoncxx::builder::basic::document to_insert{};
    to_insert.append(kvp(kKeySiteName, request.site_name()));
    to_insert.append(kvp(kKeySiteCustomerId, request.customer_id()));
    to_insert.append(kvp(kKeySiteCountry, request.country()));
    to_insert.append(kvp(kKeySiteRegion, request.region()));
    // 缺省（未显式传入）默认生产环境
    to_insert.append(kvp(kKeySiteIsProduction, request.has_is_production()
                                                   ? request.is_production()
                                                   : true));
    to_insert.append(kvp(kKeySiteUpdatedAt, GetCurrentTimeString()));

    auto result = cl_site_info.insert_one(to_insert.view());
    if (!result || result->result().inserted_count() == 0) {
      response.set_message("创建场地失败");
      return false;
    }
    response.set_id(result->inserted_id().get_oid().value.to_string());
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "CreateSite failed: " << e.what();
    response.set_message("创建场地失败");
    return false;
  }
}

bool SiteDao::Update(const UpdateSiteHttpRequest &request,
                     UpdateSiteHttpResponse &response) {
  try {
    auto client = pool_.acquire();
    auto db_necessi = (*client)[kDbNecessi];
    auto cl_site_info = db_necessi[kClSiteInfo];

    bsoncxx::builder::basic::document update_fields{};
    if (request.has_site_name()) {
      update_fields.append(kvp(kKeySiteName, request.site_name()));
    }
    if (request.has_customer_id()) {
      update_fields.append(kvp(kKeySiteCustomerId, request.customer_id()));
    }
    if (request.has_country()) {
      update_fields.append(kvp(kKeySiteCountry, request.country()));
    }
    if (request.has_region()) {
      update_fields.append(kvp(kKeySiteRegion, request.region()));
    }
    if (request.has_is_production()) {
      update_fields.append(kvp(kKeySiteIsProduction, request.is_production()));
    }
    if (update_fields.view().empty()) {
      return true;
    }
    update_fields.append(kvp(kKeySiteUpdatedAt, GetCurrentTimeString()));

    const auto filter = make_document(kvp(kKeyId, bsoncxx::oid(request.id())));
    const auto update = make_document(kvp("$set", update_fields.extract()));
    const auto result = cl_site_info.update_one(filter.view(), update.view());
    if (!result || result->matched_count() == 0) {
      response.set_message("场地不存在");
      return false;
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "UpdateSite failed: " << e.what();
    response.set_message("更新场地失败");
    return false;
  }
}

bool SiteDao::Delete(const DeleteSiteHttpRequest &request,
                     DeleteSiteHttpResponse &response) {
  try {
    auto client = pool_.acquire();
    auto db_necessi = (*client)[kDbNecessi];
    auto cl_user_info = db_necessi[kClUserInfo];

    const int64_t bound_users = cl_user_info.count_documents(
        make_document(kvp(kKeySiteId, request.id())));
    if (bound_users > 0) {
      response.set_message("该场地下存在用户，无法删除");
      return false;
    }

    const int64_t bound_devices = db_necessi[kClDeviceInfo].count_documents(
        make_document(kvp(kKeySiteId, request.id())));
    if (bound_devices > 0) {
      response.set_message("该场地下存在设备，无法删除");
      return false;
    }

    const int64_t bound_servers = db_necessi[kClServerInfo].count_documents(
        make_document(kvp(kKeySiteId, request.id())));
    if (bound_servers > 0) {
      response.set_message("该场地下存在服务器，无法删除");
      return false;
    }

    auto cl_site_info = db_necessi[kClSiteInfo];
    const auto result = cl_site_info.delete_one(
        make_document(kvp(kKeyId, bsoncxx::oid(request.id()))));
    if (!result || result->deleted_count() == 0) {
      response.set_message("场地不存在");
      return false;
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "DeleteSite failed: " << e.what();
    response.set_message("删除场地失败");
    return false;
  }
}

bool SiteDao::GetName(const std::string &site_id, std::string &site_name) {
  try {
    auto client = pool_.acquire();
    auto cl_site_info = (*client)[kDbNecessi][kClSiteInfo];
    const auto doc = cl_site_info.find_one(
        make_document(kvp(kKeyId, bsoncxx::oid(site_id))));
    if (!doc) {
      return false;
    }
    auto iter = doc->view().find(kKeySiteName);
    if (iter == doc->view().end()) {
      return false;
    }
    site_name = iter->get_string().value;
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "GetSiteName failed: " << e.what();
    return false;
  }
}

std::map<std::string, std::string> SiteDao::GetSiteNameMap() {
  std::map<std::string, std::string> site_names;
  try {
    auto client = pool_.acquire();
    auto cl_site_info = (*client)[kDbNecessi][kClSiteInfo];
    auto cursor = cl_site_info.find({});
    for (const auto &doc : cursor) {
      auto id_iter = doc.find(kKeyId);
      auto name_iter = doc.find(kKeySiteName);
      if (id_iter != doc.end() && name_iter != doc.end() &&
          name_iter->type() == bsoncxx::type::k_string) {
        site_names[id_iter->get_oid().value.to_string()] =
            std::string(name_iter->get_string().value);
      }
    }
  } catch (const std::exception &e) {
    LOG(ERROR) << "GetSiteNameMap failed: " << e.what();
  }
  return site_names;
}

bool SiteDao::GetProduction(const std::string &site_id, bool &is_production) {
  try {
    auto client = pool_.acquire();
    auto cl_site_info = (*client)[kDbNecessi][kClSiteInfo];
    const auto doc = cl_site_info.find_one(
        make_document(kvp(kKeyId, bsoncxx::oid(site_id))));
    if (!doc) {
      // 调用方（告警引擎）按"查询失败 = 生产环境"处理，即继续上报。
      // 此处必须留痕：场地删除重建后 site_id 成孤儿（server_info.site_id
      // 仍指向旧 id）时，测试场地会一直按生产上报告警而无任何线索
      LOG(WARNING) << "SiteDao::GetProduction: site not found, site_id="
                   << site_id << ", treat as production";
      return false;
    }
    auto iter = doc->view().find(kKeySiteIsProduction);
    // 缺省（老数据无该字段）默认生产环境
    if (iter == doc->view().end()) {
      LOG(INFO) << "SiteDao::GetProduction: no is_production field, site_id="
                << site_id << ", treat as production";
      is_production = true;
      return true;
    }
    if (iter->type() != bsoncxx::type::k_bool) {
      LOG(WARNING) << "SiteDao::GetProduction: is_production is not bool, "
                   << "site_id=" << site_id << ", treat as production";
      is_production = true;
      return true;
    }
    is_production = iter->get_bool().value;
    return true;
  } catch (const std::exception &e) {
    // site_id 非法（bsoncxx::oid 构造抛异常，见头文件约定）/DB 异常
    LOG(ERROR) << "SiteDao::GetProduction failed, site_id=" << site_id << ": "
               << e.what();
    return false;
  }
}

}  // namespace greenseer
