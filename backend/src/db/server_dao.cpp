#include "server_dao.hpp"

#include <absl/log/log.h>
#include <google/protobuf/repeated_ptr_field.h>

#include <cstdint>
#include <exception>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "bsoncxx/array/value-fwd.hpp"
#include "bsoncxx/builder/basic/array-fwd.hpp"
#include "bsoncxx/builder/basic/document-fwd.hpp"
#include "bsoncxx/document/view-fwd.hpp"
#include "bsoncxx/document/view_or_value.hpp"
#include "bsoncxx/oid-fwd.hpp"
#include "bsoncxx/types-fwd.hpp"
#include "db/site_dao.hpp"
#include "mongocxx/pool-fwd.hpp"
#include "mongodb_constants.hpp"
#include "server_http.pb.h"
#include "server_util.pb.h"

using bsoncxx::builder::basic::kvp;
using bsoncxx::builder::basic::make_document;

namespace greenseer {

namespace {

constexpr std::string_view kKeyServerName = "name";
constexpr std::string_view kKeyServerDescription = "description";
constexpr std::string_view kKeyServerIp = "ip";
constexpr std::string_view kKeyServerVipConfigs = "vip_configs";
constexpr std::string_view kKeyServerType = "type";

constexpr std::string_view kKeyVipRole = "role";
constexpr std::string_view kKeyVipVirtualIp = "virtual_ip";
constexpr std::string_view kKeyVipPrefixLen = "prefix_len";
constexpr std::string_view kKeyVipInterfaceName = "interface_name";
constexpr std::string_view kKeyVipVirtualRouterId = "virtual_router_id";
constexpr std::string_view kKeyVipPriority = "priority";
constexpr std::string_view kKeyVipAuthPass = "auth_pass";
constexpr std::string_view kKeyVipRouterId = "router_id";
constexpr std::string_view kKeyVipNopreempt = "nopreempt";

void ApplyVipConfigFromDocument(const bsoncxx::document::view &config_view,
                                VipConfig *config) {
  auto iter = config_view.find(kKeyVipRole);
  if (iter != config_view.end() && iter->type() == bsoncxx::type::k_int32) {
    config->set_role(static_cast<VipRole>(iter->get_int32().value));
  }
  iter = config_view.find(kKeyVipVirtualIp);
  if (iter != config_view.end()) {
    config->set_virtual_ip(iter->get_string().value);
  }
  iter = config_view.find(kKeyVipPrefixLen);
  if (iter != config_view.end() && iter->type() == bsoncxx::type::k_int32) {
    config->set_prefix_len(static_cast<uint32_t>(iter->get_int32().value));
  }
  iter = config_view.find(kKeyVipInterfaceName);
  if (iter != config_view.end()) {
    config->set_interface_name(iter->get_string().value);
  }
  iter = config_view.find(kKeyVipVirtualRouterId);
  if (iter != config_view.end() && iter->type() == bsoncxx::type::k_int32) {
    config->set_virtual_router_id(
        static_cast<uint32_t>(iter->get_int32().value));
  }
  iter = config_view.find(kKeyVipPriority);
  if (iter != config_view.end() && iter->type() == bsoncxx::type::k_int32) {
    config->set_priority(static_cast<uint32_t>(iter->get_int32().value));
  }
  iter = config_view.find(kKeyVipAuthPass);
  if (iter != config_view.end()) {
    config->set_auth_pass(iter->get_string().value);
  }
  iter = config_view.find(kKeyVipRouterId);
  if (iter != config_view.end()) {
    config->set_router_id(iter->get_string().value);
  }
  iter = config_view.find(kKeyVipNopreempt);
  if (iter != config_view.end() && iter->type() == bsoncxx::type::k_bool) {
    config->set_nopreempt(iter->get_bool().value);
  }
}

void ApplyVipConfigDocument(const bsoncxx::document::view &doc_view,
                            ServerInfo &server) {
  auto iter = doc_view.find(kKeyServerVipConfigs);
  if (iter == doc_view.end() || iter->type() != bsoncxx::type::k_array) {
    return;
  }
  for (const auto &entry : iter->get_array().value) {
    if (entry.type() != bsoncxx::type::k_document) {
      continue;
    }
    ApplyVipConfigFromDocument(entry.get_document().view(),
                               server.add_vip_configs());
  }
}

bsoncxx::builder::basic::document BuildVipConfigDocument(
    const VipConfig &config) {
  bsoncxx::builder::basic::document vip_config{};
  vip_config.append(kvp(kKeyVipRole, static_cast<int32_t>(config.role())));
  vip_config.append(kvp(kKeyVipVirtualIp, config.virtual_ip()));
  vip_config.append(
      kvp(kKeyVipPrefixLen, static_cast<int32_t>(config.prefix_len())));
  vip_config.append(kvp(kKeyVipInterfaceName, config.interface_name()));
  vip_config.append(kvp(kKeyVipVirtualRouterId,
                        static_cast<int32_t>(config.virtual_router_id())));
  vip_config.append(
      kvp(kKeyVipPriority, static_cast<int32_t>(config.priority())));
  vip_config.append(kvp(kKeyVipAuthPass, config.auth_pass()));
  vip_config.append(kvp(kKeyVipRouterId, config.router_id()));
  vip_config.append(kvp(kKeyVipNopreempt, config.nopreempt()));
  return vip_config;
}

bsoncxx::array::value BuildVipConfigsArray(
    const google::protobuf::RepeatedPtrField<VipConfig> &configs) {
  bsoncxx::builder::basic::array configs_array{};
  for (const auto &config : configs) {
    configs_array.append(BuildVipConfigDocument(config));
  }
  return configs_array.extract();
}

ServerType ReadServerType(const bsoncxx::document::view &doc) {
  auto iter = doc.find(kKeyServerType);
  if (iter == doc.end()) {
    return SERVER_TYPE_NORMAL;
  }
  int32_t value = 0;
  if (iter->type() == bsoncxx::type::k_int32) {
    value = iter->get_int32().value;
  } else if (iter->type() == bsoncxx::type::k_int64) {
    value = static_cast<int32_t>(iter->get_int64().value);
  } else {
    return SERVER_TYPE_NORMAL;
  }
  if (value != SERVER_TYPE_UNSPECIFIED && value != SERVER_TYPE_NORMAL &&
      value != SERVER_TYPE_PALLET) {
    LOG(WARNING) << "server_info.type has unknown value " << value
                 << ", fallback to SERVER_TYPE_NORMAL";
  }
  return (value == SERVER_TYPE_PALLET) ? SERVER_TYPE_PALLET
                                       : SERVER_TYPE_NORMAL;
}

void ApplyServerDocument(const bsoncxx::document::view &doc, ServerInfo &info) {
  info.set_id(doc[kKeyId].get_oid().value.to_string());
  info.set_name(doc[kKeyServerName].get_string().value);
  auto iter = doc.find(kKeyServerDescription);
  if (iter != doc.end()) {
    info.set_description(iter->get_string().value);
  }
  iter = doc.find(kKeyServerIp);
  if (iter != doc.end()) {
    info.set_ip(iter->get_string().value);
  }
  iter = doc.find(kKeySiteId);
  if (iter != doc.end()) {
    info.set_site_id(iter->get_string().value);
  }
  iter = doc.find(kKeySiteName);
  if (iter != doc.end()) {
    info.set_site_name(iter->get_string().value);
  }
  info.set_type(ReadServerType(doc));
  ApplyVipConfigDocument(doc, info);
}

}  // namespace

ServerDao::ServerDao(mongocxx::pool &pool, SiteDao &site_dao)
    : pool_(pool), site_dao_(site_dao) {
  try {
    auto client = pool_.acquire();
    auto server_collection = (*client)[kDbNecessi][kClServerInfo];
    // IP 允许跨场地重复（各场地同一套 IP 模板），只建普通索引便于查询
    server_collection.create_index(make_document(kvp(kKeyServerIp, 1)));
  } catch (const std::exception &e) {
    LOG(ERROR) << "Create index failed: " << e.what();
  }
}

bool ServerDao::List(ListServersHttpResponse &response,
                     std::optional<std::string_view> site_id) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClServerInfo];

    bsoncxx::document::view_or_value filter = {};
    bsoncxx::builder::basic::document site_filter{};
    if (site_id.has_value() && !site_id->empty()) {
      site_filter.append(kvp(kKeySiteId, std::string(*site_id)));
      filter = site_filter.view();
    }

    auto cursor = collection.find(filter);
    for (const auto &doc : cursor) {
      ServerInfo server;
      ApplyServerDocument(doc, server);
      *response.add_servers() = std::move(server);
    }
    // site_name 从 site_info join 填充（旧快照仅在查不到时兜底）
    const auto site_names = site_dao_.GetSiteNameMap();
    FillSiteNamesFromMap(response.mutable_servers(), site_names);
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "ListServers failed: " << e.what();
    return false;
  }
}

bool ServerDao::Create(const CreateServerHttpRequest &request,
                       CreateServerHttpResponse &response) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClServerInfo];

    bsoncxx::builder::basic::document to_insert{};
    to_insert.append(kvp(kKeyServerName, request.name()));
    to_insert.append(kvp(kKeyServerIp, request.ip()));
    to_insert.append(kvp(kKeySiteId, request.site_id()));
    to_insert.append(
        kvp(kKeyServerType,
            static_cast<int32_t>(request.type() == SERVER_TYPE_PALLET
                                     ? SERVER_TYPE_PALLET
                                     : SERVER_TYPE_NORMAL)));
    if (request.has_description()) {
      to_insert.append(kvp(kKeyServerDescription, request.description()));
    }

    auto result = collection.insert_one(to_insert.view());
    if (!result || result->result().inserted_count() == 0) {
      response.set_message("插入新服务器失败");
      return false;
    }
    response.set_id(result->inserted_id().get_oid().value.to_string());
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "CreateServer failed: " << e.what();
    response.set_message("插入新服务器失败");
    return false;
  }
}

bool ServerDao::Delete(const DeleteServerHttpRequest &request,
                       DeleteServerHttpResponse &response) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClServerInfo];
    const auto result = collection.delete_one(
        make_document(kvp(kKeyId, bsoncxx::oid(request.id()))));
    if (!result || result->deleted_count() == 0) {
      response.set_message("服务器不存在");
      return false;
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "DeleteServer failed: " << e.what();
    response.set_message("删除服务器失败");
    return false;
  }
}

bool ServerDao::GetById(const std::string &server_id, ServerInfo &info) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClServerInfo];
    const auto doc = collection.find_one(
        make_document(kvp(kKeyId, bsoncxx::oid(server_id))));
    if (!doc) {
      return false;
    }
    ApplyServerDocument(doc->view(), info);
    // site_name 从 site_info join 填充（旧快照仅在查不到时兜底）
    if (!info.site_id().empty()) {
      std::string site_name;
      if (site_dao_.GetName(info.site_id(), site_name)) {
        info.set_site_name(site_name);
      }
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "GetServer failed: " << e.what();
    return false;
  }
}

bool ServerDao::UpdateServerVipConfig(
    const std::string &server_id,
    const google::protobuf::RepeatedPtrField<VipConfig> &vip_configs) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClServerInfo];
    const auto filter_doc = make_document(kvp(kKeyId, bsoncxx::oid(server_id)));
    auto vip_array = BuildVipConfigsArray(vip_configs);
    const auto update_doc = make_document(kvp(
        "$set", make_document(kvp(kKeyServerVipConfigs, vip_array.view()))));
    const auto result =
        collection.update_one(filter_doc.view(), update_doc.view());
    return static_cast<bool>(result) && result->matched_count() != 0U;
  } catch (const std::exception &e) {
    LOG(ERROR) << "UpdateServerVipConfig failed: " << e.what();
    return false;
  }
}

// 参数顺序固定为 site_id/virtual_ip/exclude_server_id，调用点均具名传参
// NOLINTBEGIN(bugprone-easily-swappable-parameters)
bool ServerDao::FindMasterServerForVipInSite(
    std::string_view site_id, const std::string &virtual_ip,
    const std::string &exclude_server_id, ServerInfo &out) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClServerInfo];
    bsoncxx::builder::basic::document filter{};
    filter.append(kvp(kKeySiteId, site_id));
    // exclude_server_id 为空表示不排除（bsoncxx::oid("") 会抛异常，不可构造
    // $ne）
    if (!exclude_server_id.empty()) {
      filter.append(kvp(
          kKeyId, make_document(kvp("$ne", bsoncxx::oid(exclude_server_id)))));
    }
    filter.append(kvp(
        kKeyServerVipConfigs,
        make_document(kvp("$elemMatch",
                          make_document(kvp(kKeyVipRole, static_cast<int32_t>(
                                                             VIP_ROLE_MASTER)),
                                        kvp(kKeyVipVirtualIp, virtual_ip))))));
    const auto doc = collection.find_one(filter.view());
    if (!doc) {
      return false;
    }
    const auto doc_view = doc->view();
    out.set_id(doc_view[kKeyId].get_oid().value.to_string());
    out.set_name(doc_view[kKeyServerName].get_string().value);
    out.set_ip(doc_view[kKeyServerIp].get_string().value);
    out.set_type(ReadServerType(doc_view));
    ApplyVipConfigDocument(doc_view, out);
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "FindMasterServerForVipInSite failed: " << e.what();
    return false;
  }
}
// NOLINTEND(bugprone-easily-swappable-parameters)

}  // namespace greenseer
