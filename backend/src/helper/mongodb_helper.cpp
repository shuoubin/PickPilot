#include "mongodb_helper.hpp"

#include <chrono>
#include <optional>
#include <string_view>

#include "absl/log/log.h"
#include "container.pb.h"
#include "mongocxx/options/find.hpp"
#include "mongocxx/options/index.hpp"
#include "mongocxx/pipeline.hpp"
#include "timestamp.hpp"

using bsoncxx::builder::basic::array;
using bsoncxx::builder::basic::document;
using bsoncxx::builder::basic::kvp;
using bsoncxx::builder::basic::make_array;
using bsoncxx::builder::basic::make_document;

namespace greenseer {

constexpr std::string_view kDbNecessi = "necessi";

constexpr std::string_view kClServerInfo = "server_info";
constexpr std::string_view kClWorkstationInfo = "workstation_info";
constexpr std::string_view kClSiteInfo = "site_info";
constexpr std::string_view kClGrabDataDetail = "grab_data_detail";
constexpr std::string_view kClUpdateVersion = "update_version";
constexpr std::string_view kClUserInfo = "user_info";

constexpr std::string_view kKeyUsername = "username";
constexpr std::string_view kKeyPasswordHash = "password_hash";
constexpr std::string_view kKeyUserRole = "role";
constexpr std::string_view kKeyCreatedAt = "created_at";

constexpr std::string_view kKeyWorkstationId = "workstation_id";
constexpr std::string_view kKeyId = "_id";

constexpr std::string_view kKeyWorkstationName = "name";
constexpr std::string_view kKeyWorkstationNameAlt = "workstation_name";
constexpr std::string_view kKeyWorkstationVip = "vip";
constexpr std::string_view kKeyWorkstationSiteId = "site_id";
constexpr std::string_view kKeyWorkstationEnvs = "envs";
constexpr std::string_view kKeyWorkstationDescription = "description";
constexpr std::string_view kKeyWorkstationContainer = "container";
constexpr std::string_view kKeyWorkstationProductionCode = "production_code";
constexpr std::string_view kKeyWorkstationNumber = "workstation_number";

constexpr std::string_view kKeyContainerName = "name";
constexpr std::string_view kKeyContainerImage = "image";

constexpr std::string_view kKeyUpdateVersion = "version";
constexpr std::string_view kKeyUpdateTime = "update_time";
constexpr std::string_view kKeyUpdateContainerName = "container_name";
constexpr std::string_view kKeyUpdateImage = "image";
constexpr std::string_view kKeyUpdatePreviousVersion = "previous_version";
constexpr std::string_view kKeyUpdateLegacyContainerName = "name";
constexpr std::string_view kKeyUpdateLegacyImages = "images";

constexpr std::string_view kKeyServerName = "name";
constexpr std::string_view kKeyServerDiskThresholdPercent =
    "disk_threshold_percent";
constexpr std::string_view kKeyServerDescription = "description";
constexpr std::string_view kKeyServerIp = "ip";
constexpr std::string_view kKeyServerSiteId = "site_id";
constexpr std::string_view kKeyServerVipConfig = "vip_config";
constexpr std::string_view kKeyServerVipConfigs = "vip_configs";
constexpr std::string_view kKeyVipRole = "role";
constexpr std::string_view kKeyVipVirtualIp = "virtual_ip";
constexpr std::string_view kKeyVipPrefixLen = "prefix_len";
constexpr std::string_view kKeyVipInterfaceName = "interface_name";
constexpr std::string_view kKeyVipVirtualRouterId = "virtual_router_id";
constexpr std::string_view kKeyVipPriority = "priority";
constexpr std::string_view kKeyVipAuthPass = "auth_pass";
constexpr std::string_view kKeyVipRouterId = "router_id";
constexpr std::string_view kKeyVipNopreempt = "nopreempt";

constexpr std::string_view kKeySiteCustomerId = "customer_id";
constexpr std::string_view kKeySiteCountry = "country";
constexpr std::string_view kKeySiteRegion = "region";
constexpr std::string_view kKeySiteName = "site_name";
constexpr std::string_view kKeySiteUpdatedAt = "updated_at";

constexpr double kDefaultDiskThresholdPercent = 0.8;

//// 产量查询相关 ////

constexpr std::string_view kKeyGrabDataCurrentStampStr = "current_stamp_str";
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

namespace {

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
}

void ParseWorkstationDocument(const bsoncxx::document::view &doc_view,
                              const std::string &workstation_id,
                              WorkstationInfo &info) {
  info.set_id(workstation_id);
  auto iter = doc_view.find(kKeyWorkstationName);
  if (iter != doc_view.end()) {
    info.set_name(iter->get_string().value);
  } else {
    iter = doc_view.find(kKeyWorkstationNameAlt);
    if (iter != doc_view.end()) {
      info.set_name(iter->get_string().value);
    }
  }
  iter = doc_view.find(kKeyWorkstationSiteId);
  if (iter != doc_view.end()) {
    info.set_site_id(iter->get_string().value);
  }
  iter = doc_view.find(kKeySiteName);
  if (iter != doc_view.end()) {
    info.set_site_name(iter->get_string().value);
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
  if (iter != doc_view.end() && iter->type() == bsoncxx::type::k_array) {
    for (const auto &entry : iter->get_array().value) {
      if (entry.type() != bsoncxx::type::k_document) {
        continue;
      }
      ApplyVipConfigFromDocument(entry.get_document().view(),
                                 server.add_vip_configs());
    }
    return;
  }

  iter = doc_view.find(kKeyServerVipConfig);
  if (iter == doc_view.end() || iter->type() != bsoncxx::type::k_document) {
    return;
  }
  ApplyVipConfigFromDocument(iter->get_document().view(),
                             server.add_vip_configs());
}

document BuildVipConfigDocument(const VipConfig &config) {
  document vip_config{};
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

}  // namespace

MongodbHelper::MongodbHelper(const std::string &uri)
    : pool_(mongocxx::uri(uri)) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClUpdateVersion];
    collection.create_index(
        make_document(kvp(kKeyWorkstationId, 1), kvp(kKeyUpdateTime, -1)));
    collection.create_index(make_document(kvp(kKeyUpdateTime, -1)));

    auto server_collection = (*client)[kDbNecessi][kClServerInfo];
    server_collection.create_index(make_document(kvp(kKeyServerIp, 1)),
                                   mongocxx::options::index{}.unique(true));

    auto user_collection = (*client)[kDbNecessi][kClUserInfo];
    user_collection.create_index(make_document(kvp(kKeyUsername, 1)),
                                 mongocxx::options::index{}.unique(true));
  } catch (const std::exception &e) {
    LOG(ERROR) << "Create index failed: " << e.what();
  }
}

bool MongodbHelper::ListServers(GetServerResponse &response,
                                std::optional<std::string_view> site_id) {
  try {
    auto client = pool_.acquire();
    auto db_necessi = (*client)[kDbNecessi];
    auto cl_server_info = db_necessi[kClServerInfo];

    bsoncxx::document::view_or_value filter = {};
    document site_filter{};
    if (site_id.has_value() && !site_id->empty()) {
      site_filter.append(kvp(kKeyServerSiteId, std::string(*site_id)));
      filter = site_filter.view();
    }

    auto cursor = cl_server_info.find(filter);
    for (const auto &doc : cursor) {
      auto *server = response.add_servers();
      server->set_id(doc[kKeyId].get_oid().value.to_string());
      server->set_name(doc[kKeyServerName].get_string());
      server->set_ip(doc[kKeyServerIp].get_string().value);
      server->set_disk_threshold_percent(
          GetServerDiskThresholdFromDocument(doc));
      auto iter = doc.find(kKeyServerSiteId);
      if (iter != doc.end()) {
        server->set_site_id(iter->get_string().value);
      }
      iter = doc.find(kKeySiteName);
      if (iter != doc.end()) {
        server->set_site_name(iter->get_string().value);
      }
      iter = doc.find(kKeyServerDescription);
      if (iter != doc.end()) {
        server->set_description(iter->get_string());
      }
      ApplyVipConfigDocument(doc, *server);
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "ListServers failed: " << e.what();
    return false;
  }
}

bool MongodbHelper::CreateServer(const CreateServerRequest &request,
                                 CreateServerResponse &response) {
  try {
    auto client = pool_.acquire();
    auto db_necessi = (*client)[kDbNecessi];
    auto cl_server_info = db_necessi[kClServerInfo];

    document to_insert{};
    to_insert.append(kvp(kKeyServerName, request.name()));
    to_insert.append(kvp(kKeyServerIp, request.ip()));
    to_insert.append(kvp(kKeyServerSiteId, request.site_id()));
    to_insert.append(
        kvp(kKeyServerDiskThresholdPercent, kDefaultDiskThresholdPercent));
    if (!request.site_name().empty()) {
      to_insert.append(kvp(kKeySiteName, request.site_name()));
    }
    if (request.has_description()) {
      to_insert.append(kvp(kKeyServerDescription, request.description()));
    }
    auto result = cl_server_info.insert_one(to_insert.view());
    if (!result || result->result().inserted_count() == 0) {
      response.set_message("插入新服务器失败");
      LOG(ERROR) << "Insert server failed: " << request.DebugString();
      return false;
    }
    response.set_id(result->inserted_id().get_oid().value.to_string());
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "CreateServer failed: " << e.what();
    return false;
  }
}

bool MongodbHelper::FindServerByIp(const std::string &server_ip,
                                   ServerInfo &out) {
  try {
    auto client = pool_.acquire();
    auto cl_server_info = (*client)[kDbNecessi][kClServerInfo];
    const auto doc =
        cl_server_info.find_one(make_document(kvp(kKeyServerIp, server_ip)));
    if (!doc) {
      return false;
    }
    const auto doc_view = doc->view();
    out.set_id(doc_view[kKeyId].get_oid().value.to_string());
    out.set_name(doc_view[kKeyServerName].get_string().value);
    out.set_ip(server_ip);
    out.set_disk_threshold_percent(
        GetServerDiskThresholdFromDocument(doc_view));
    auto iter = doc_view.find(kKeyServerSiteId);
    if (iter != doc_view.end()) {
      out.set_site_id(iter->get_string().value);
    }
    iter = doc_view.find(kKeySiteName);
    if (iter != doc_view.end()) {
      out.set_site_name(iter->get_string().value);
    }
    iter = doc_view.find(kKeyServerDescription);
    if (iter != doc_view.end()) {
      out.set_description(iter->get_string().value);
    }
    ApplyVipConfigDocument(doc_view, out);
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "FindServerByIp failed: " << e.what();
    return false;
  }
}

bool MongodbHelper::GetServer(const std::string &server_id, ServerInfo &out) {
  try {
    auto client = pool_.acquire();
    auto db_necessi = (*client)[kDbNecessi];
    auto cl_server_info = db_necessi[kClServerInfo];
    const auto doc = cl_server_info.find_one(
        make_document(kvp(kKeyId, bsoncxx::oid(server_id))).view());
    if (!doc) {
      return false;
    }
    const auto doc_view = doc->view();
    out.set_id(server_id);
    out.set_name(doc_view[kKeyServerName].get_string().value);
    out.set_ip(doc_view[kKeyServerIp].get_string().value);
    out.set_disk_threshold_percent(
        GetServerDiskThresholdFromDocument(doc_view));
    auto iter = doc_view.find(kKeyServerSiteId);
    if (iter != doc_view.end()) {
      out.set_site_id(iter->get_string().value);
    }
    iter = doc_view.find(kKeySiteName);
    if (iter != doc_view.end()) {
      out.set_site_name(iter->get_string().value);
    }
    iter = doc_view.find(kKeyServerDescription);
    if (iter != doc_view.end()) {
      out.set_description(iter->get_string().value);
    }
    ApplyVipConfigDocument(doc_view, out);
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "GetServer failed: " << e.what();
    return false;
  }
}

bool MongodbHelper::UpdateServerDiskThreshold(const std::string &server_id,
                                              double threshold_percent) {
  try {
    auto client = pool_.acquire();
    auto db_necessi = (*client)[kDbNecessi];
    auto cl_server_info = db_necessi[kClServerInfo];
    auto filter_doc = make_document(kvp(kKeyId, bsoncxx::oid(server_id)));
    auto update_doc = make_document(kvp(
        "$set",
        make_document(kvp(kKeyServerDiskThresholdPercent, threshold_percent))));
    auto result =
        cl_server_info.update_one(filter_doc.view(), update_doc.view());
    return static_cast<bool>(result) && result->matched_count() != 0U;
  } catch (const std::exception &e) {
    LOG(ERROR) << "UpdateServerDiskThreshold failed: " << e.what();
    return false;
  }
}

bool MongodbHelper::FindMasterServerForVipInSite(
    std::string_view site_id, const std::string &virtual_ip,
    const std::string &exclude_server_id, ServerInfo &out) {
  try {
    auto client = pool_.acquire();
    auto cl_server_info = (*client)[kDbNecessi][kClServerInfo];
    const auto filter = make_document(
        kvp(kKeyServerSiteId, site_id),
        kvp(kKeyId, make_document(kvp("$ne", bsoncxx::oid(exclude_server_id)))),
        kvp(kKeyServerVipConfigs,
            make_document(
                kvp("$elemMatch",
                    make_document(
                        kvp(kKeyVipRole, static_cast<int32_t>(VIP_ROLE_MASTER)),
                        kvp(kKeyVipVirtualIp, virtual_ip))))));
    const auto doc = cl_server_info.find_one(filter.view());
    if (!doc) {
      return false;
    }
    const auto doc_view = doc->view();
    out.set_id(doc_view[kKeyId].get_oid().value.to_string());
    out.set_name(doc_view[kKeyServerName].get_string().value);
    out.set_ip(doc_view[kKeyServerIp].get_string().value);
    out.set_disk_threshold_percent(
        GetServerDiskThresholdFromDocument(doc_view));
    ApplyVipConfigDocument(doc_view, out);
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "FindMasterServerForVipInSite failed: " << e.what();
    return false;
  }
}

bool MongodbHelper::UpdateServerVipConfig(
    const std::string &server_id,
    const google::protobuf::RepeatedPtrField<VipConfig> &vip_configs) {
  try {
    auto client = pool_.acquire();
    auto cl_server_info = (*client)[kDbNecessi][kClServerInfo];
    auto filter_doc = make_document(kvp(kKeyId, bsoncxx::oid(server_id)));
    auto vip_array = BuildVipConfigsArray(vip_configs);
    auto update_doc = make_document(kvp(
        "$set", make_document(kvp(kKeyServerVipConfigs, vip_array.view()))));
    auto result =
        cl_server_info.update_one(filter_doc.view(), update_doc.view());
    return static_cast<bool>(result) && result->matched_count() != 0U;
  } catch (const std::exception &e) {
    LOG(ERROR) << "UpdateServerVipConfig failed: " << e.what();
    return false;
  }
}

bool MongodbHelper::DeleteServer(const DeleteServerRequest &request,
                                 DeleteServerResponse &response) {
  try {
    auto client = pool_.acquire();
    auto db_necessi = (*client)[kDbNecessi];
    auto cl_server_info = db_necessi[kClServerInfo];
    const auto &to_delete_id = request.id();

    auto deleted_doc = cl_server_info.find_one_and_delete(
        make_document(kvp(kKeyId, bsoncxx::oid(to_delete_id))).view());
    if (!deleted_doc) {
      response.set_message("服务器不存在");
      LOG(ERROR) << "Server not found: " << request.DebugString();
      return false;
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "DeleteServer failed: " << e.what();
    return false;
  }
}

bool MongodbHelper::ListSites(GetSiteResponse &response,
                              std::optional<std::string_view> site_id) {
  try {
    auto client = pool_.acquire();
    auto db_necessi = (*client)[kDbNecessi];
    auto cl_site_info = db_necessi[kClSiteInfo];

    bsoncxx::document::view_or_value filter = {};
    document site_filter{};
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
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "ListSites failed: " << e.what();
    return false;
  }
}

bool MongodbHelper::GetWorkstation(const std::string &workstation_id,
                                   WorkstationInfo &info) {
  try {
    auto client = pool_.acquire();
    auto db_necessi = (*client)[kDbNecessi];
    auto cl_workstation_info = db_necessi[kClWorkstationInfo];
    const auto doc = cl_workstation_info.find_one(
        make_document(kvp(kKeyId, bsoncxx::oid(workstation_id))).view());
    if (!doc) {
      return false;
    }
    ParseWorkstationDocument(doc->view(), workstation_id, info);
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "GetWorkstation failed: " << e.what();
    return false;
  }
}

bool MongodbHelper::ListWorkstations(GetWorkstationResponse &response,
                                     std::optional<std::string_view> site_id) {
  try {
    auto client = pool_.acquire();
    auto db_necessi = (*client)[kDbNecessi];
    auto cl_workstation_info = db_necessi[kClWorkstationInfo];

    bsoncxx::document::view_or_value filter = {};
    document site_filter{};
    if (site_id.has_value() && !site_id->empty()) {
      site_filter.append(kvp(kKeyWorkstationSiteId, std::string(*site_id)));
      filter = site_filter.view();
    }

    auto cursor = cl_workstation_info.find(filter);
    for (const auto &doc : cursor) {
      const std::string workstation_id =
          doc[kKeyId].get_oid().value.to_string();
      WorkstationInfo parsed;
      ParseWorkstationDocument(doc, workstation_id, parsed);
      *response.add_workstations() = std::move(parsed);
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "ListWorkstations failed: " << e.what();
    return false;
  }
}

bool MongodbHelper::InsertWorkstation(const CreateWorkstationRequest &request,
                                      const std::string &workstation_id) {
  try {
    auto client = pool_.acquire();
    auto db_necessi = (*client)[kDbNecessi];
    auto cl_workstation_info = db_necessi[kClWorkstationInfo];

    auto envs_builder = array{};
    for (const auto &env : request.envs()) {
      envs_builder.append(env);
    }

    document to_insert{};
    to_insert.append(kvp(kKeyId, bsoncxx::oid(workstation_id)));
    to_insert.append(kvp(kKeyWorkstationId, workstation_id));
    to_insert.append(kvp(kKeyWorkstationName, request.name()));
    to_insert.append(kvp(kKeyWorkstationNameAlt, request.name()));
    to_insert.append(kvp(kKeyWorkstationVip, request.vip()));
    to_insert.append(kvp(kKeyWorkstationSiteId, request.site_id()));
    if (!request.site_name().empty()) {
      to_insert.append(kvp(kKeySiteName, request.site_name()));
    }
    to_insert.append(kvp(kKeyWorkstationEnvs, envs_builder.view()));
    if (!request.production_code().empty()) {
      to_insert.append(
          kvp(kKeyWorkstationProductionCode, request.production_code()));
    }
    if (request.workstation_number() != 0) {
      to_insert.append(
          kvp(kKeyWorkstationNumber, request.workstation_number()));
    }
    if (request.has_description()) {
      to_insert.append(kvp(kKeyWorkstationDescription, request.description()));
    }
    auto result = cl_workstation_info.insert_one(to_insert.view());
    return result && result->result().inserted_count() > 0;
  } catch (const std::exception &e) {
    LOG(ERROR) << "InsertWorkstation failed: " << e.what();
    return false;
  }
}

bool MongodbHelper::DeleteWorkstation(const DeleteWorkstationRequest &request) {
  try {
    auto client = pool_.acquire();
    auto db_necessi = (*client)[kDbNecessi];
    auto cl_workstation_info = db_necessi[kClWorkstationInfo];
    const auto to_delete =
        make_document(kvp(kKeyId, bsoncxx::oid(request.id())));
    const auto deleted_doc =
        cl_workstation_info.find_one_and_delete(to_delete.view());
    if (!deleted_doc) {
      LOG(WARNING) << "Workstation record not found or already deleted: "
                   << request.id();
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "DeleteWorkstation failed: " << e.what();
    return false;
  }
}

bool MongodbHelper::UpsertWorkstationContainer(
    const std::string &workstation_id,
    const WorkstationContainerInfo &container_info) {
  try {
    auto client = pool_.acquire();
    auto db_necessi = (*client)[kDbNecessi];
    auto cl_workstation_info = db_necessi[kClWorkstationInfo];
    const auto filter =
        make_document(kvp(kKeyId, bsoncxx::oid(workstation_id)));
    const auto update = make_document(kvp(
        "$set",
        make_document(kvp(
            kKeyWorkstationContainer,
            make_document(kvp(kKeyContainerName, container_info.name()),
                          kvp(kKeyContainerImage, container_info.image()))))));
    const auto result =
        cl_workstation_info.update_one(filter.view(), update.view());
    return result && result->matched_count() > 0;
  } catch (const std::exception &e) {
    LOG(ERROR) << "UpsertWorkstationContainer failed: " << e.what();
    return false;
  }
}

bool MongodbHelper::InsertUpdateVersion(const std::string &workstation_id,
                                        const std::string &version,
                                        const std::string &container_name,
                                        const std::string &image,
                                        const std::string &previous_version) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClUpdateVersion];

    const auto record = make_document(
        kvp(kKeyWorkstationId, workstation_id), kvp(kKeyUpdateVersion, version),
        kvp(kKeyUpdateTime,
            bsoncxx::types::b_date{std::chrono::system_clock::now()}),
        kvp(kKeyUpdateContainerName, container_name),
        kvp(kKeyUpdateImage, image),
        kvp(kKeyUpdatePreviousVersion, previous_version));
    const auto result = collection.insert_one(record.view());
    return result && result->result().inserted_count() > 0;
  } catch (const std::exception &e) {
    LOG(ERROR) << "InsertUpdateVersion failed: " << e.what();
    return false;
  }
}

bool MongodbHelper::ListUpdateVersions(const QueryUpdateVersionRequest &request,
                                       QueryUpdateVersionResponse &response) {
  try {
    auto client = pool_.acquire();
    auto db_necessi = (*client)[kDbNecessi];
    auto collection = db_necessi[kClUpdateVersion];

    document time_filter;
    if (request.start_time() > 0) {
      time_filter.append(
          kvp("$gte", bsoncxx::types::b_date{
                          std::chrono::milliseconds{request.start_time()}}));
    }
    if (request.end_time() > 0) {
      time_filter.append(
          kvp("$lte", bsoncxx::types::b_date{
                          std::chrono::milliseconds{request.end_time()}}));
    }

    document filter;
    if (!time_filter.view().empty()) {
      filter.append(kvp(kKeyUpdateTime, time_filter.extract()));
    }
    if (!request.workstation_id().empty()) {
      filter.append(kvp(kKeyWorkstationId, request.workstation_id()));
    } else if (!request.site_id().empty()) {
      auto cl_workstation_info = db_necessi[kClWorkstationInfo];
      auto workstation_ids = array{};
      auto cursor = cl_workstation_info.find(
          make_document(kvp(kKeyWorkstationSiteId, request.site_id())).view());
      for (const auto &workstation_doc : cursor) {
        auto workstation_id = workstation_doc.find(kKeyId);
        if (workstation_id != workstation_doc.end() &&
            workstation_id->type() == bsoncxx::type::k_oid) {
          workstation_ids.append(workstation_id->get_oid().value.to_string());
        }
      }
      filter.append(kvp(kKeyWorkstationId,
                        make_document(kvp("$in", workstation_ids.extract()))));
    }

    mongocxx::options::find options;
    options.sort(make_document(kvp(kKeyUpdateTime, -1), kvp(kKeyId, -1)));
    options.skip(request.page_offset());
    options.limit(request.page_size());
    options.projection(
        make_document(kvp(kKeyUpdateImage, 0), kvp(kKeyUpdateLegacyImages, 0)));

    response.set_total_count(collection.count_documents(filter.view()));
    auto cursor = collection.find(filter.view(), options);
    for (const auto &doc : cursor) {
      auto *record = response.add_records();
      auto record_id_iter = doc.find(kKeyId);
      if (record_id_iter != doc.end() &&
          record_id_iter->type() == bsoncxx::type::k_oid) {
        const auto record_id = record_id_iter->get_oid().value.to_string();
        record->set_id(record_id);
      }
      record->set_workstation_id(
          std::string(doc[kKeyWorkstationId].get_string().value));
      record->set_version(
          std::string(doc[kKeyUpdateVersion].get_string().value));
      record->set_update_time(doc[kKeyUpdateTime].get_date().value.count());
      auto container_name = doc.find(kKeyUpdateContainerName);
      if (container_name == doc.end()) {
        container_name = doc.find(kKeyUpdateLegacyContainerName);
      }
      if (container_name != doc.end() &&
          container_name->type() == bsoncxx::type::k_string) {
        record->set_container_name(container_name->get_string().value);
      }
      auto previous_version = doc.find(kKeyUpdatePreviousVersion);
      if (previous_version != doc.end() &&
          previous_version->type() == bsoncxx::type::k_string) {
        record->set_previous_version(previous_version->get_string().value);
      }
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "ListUpdateVersions failed: " << e.what();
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
      LOG(ERROR) << "Workstation ID is empty";
      return false;
    }

    auto client = pool_.acquire();
    auto db_necessi = (*client)[kDbNecessi];
    auto cl_production_reports = db_necessi[kClGrabDataDetail];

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

    auto cl_workstation_info = db_necessi[kClWorkstationInfo];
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
    LOG(ERROR) << "GetProductionHourlyReports failed: " << e.what();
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
      LOG(ERROR) << "Workstation ID is empty";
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
      LOG(ERROR) << "Invalid time interval: "
                 << request.peak_interval_minutes();
      return false;
    }

    const auto start_ts = make_date_long(request.start_time());

    auto client = pool_.acquire();
    auto db_necessi = (*client)[kDbNecessi];
    auto cl_grab_detail = db_necessi[kClGrabDataDetail];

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
    LOG(ERROR) << "GetProductionPeakReports failed: " << e.what();
    return false;
  }
}

namespace {

UserRole ParseUserRole(std::string_view role) {
  if (role == "admin") {
    return USER_ROLE_ADMIN;
  }
  if (role == "site_user") {
    return USER_ROLE_SITE;
  }
  return USER_ROLE_UNSPECIFIED;
}

std::string UserRoleToString(UserRole role) {
  switch (role) {
    case USER_ROLE_ADMIN:
      return "admin";
    case USER_ROLE_SITE:
      return "site_user";
    default:
      return "";
  }
}

void ApplyUserDocument(const bsoncxx::document::view &doc, UserInfo &user) {
  user.set_id(doc[kKeyId].get_oid().value.to_string());
  user.set_username(doc[kKeyUsername].get_string().value);
  user.set_role(ParseUserRole(doc[kKeyUserRole].get_string().value));
  auto iter = doc.find(kKeyWorkstationSiteId);
  if (iter != doc.end()) {
    user.set_site_id(iter->get_string().value);
  }
  iter = doc.find(kKeySiteName);
  if (iter != doc.end()) {
    user.set_site_name(iter->get_string().value);
  }
  iter = doc.find(kKeyCreatedAt);
  if (iter != doc.end()) {
    user.set_created_at(iter->get_string().value);
  }
}

}  // namespace

bool MongodbHelper::CountUsers(int64_t &count) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClUserInfo];
    count = collection.count_documents({});
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "CountUsers failed: " << e.what();
    return false;
  }
}

bool MongodbHelper::CreateUser(const CreateUserRequest &request,
                               const std::string &password_hash,
                               CreateUserResponse &response) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClUserInfo];

    document to_insert{};
    to_insert.append(kvp(kKeyUsername, request.username()));
    to_insert.append(kvp(kKeyPasswordHash, password_hash));
    to_insert.append(kvp(kKeyUserRole, UserRoleToString(request.role())));
    if (!request.site_id().empty()) {
      to_insert.append(kvp(kKeyWorkstationSiteId, request.site_id()));
      std::string site_name;
      if (GetSiteName(request.site_id(), site_name)) {
        to_insert.append(kvp(kKeySiteName, site_name));
      }
    }
    to_insert.append(kvp(kKeyCreatedAt, GetCurrentTimeString()));

    auto result = collection.insert_one(to_insert.view());
    if (!result || result->result().inserted_count() == 0) {
      response.set_message("创建用户失败");
      return false;
    }
    response.set_id(result->inserted_id().get_oid().value.to_string());
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "CreateUser failed: " << e.what();
    response.set_message("用户名已存在");
    return false;
  }
}

bool MongodbHelper::GetUserByUsername(const std::string &username,
                                      UserInfo &user,
                                      std::string &password_hash) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClUserInfo];
    const auto doc =
        collection.find_one(make_document(kvp(kKeyUsername, username)));
    if (!doc) {
      return false;
    }
    ApplyUserDocument(doc->view(), user);
    password_hash = doc->view()[kKeyPasswordHash].get_string().value;
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "GetUserByUsername failed: " << e.what();
    return false;
  }
}

bool MongodbHelper::GetUserById(const std::string &user_id, UserInfo &user) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClUserInfo];
    const auto doc =
        collection.find_one(make_document(kvp(kKeyId, bsoncxx::oid(user_id))));
    if (!doc) {
      return false;
    }
    ApplyUserDocument(doc->view(), user);
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "GetUserById failed: " << e.what();
    return false;
  }
}

bool MongodbHelper::ListUsers(ListUsersResponse &response) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClUserInfo];
    auto cursor = collection.find({});
    for (const auto &doc : cursor) {
      UserInfo user;
      ApplyUserDocument(doc, user);
      *response.add_users() = std::move(user);
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "ListUsers failed: " << e.what();
    return false;
  }
}

bool MongodbHelper::UpdateUser(
    const UpdateUserRequest &request,
    const std::optional<std::string> &password_hash) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClUserInfo];
    document update_fields{};
    if (password_hash.has_value()) {
      update_fields.append(kvp(kKeyPasswordHash, *password_hash));
    }
    if (request.has_role()) {
      update_fields.append(kvp(kKeyUserRole, UserRoleToString(request.role())));
    }
    if (request.has_site_id()) {
      update_fields.append(kvp(kKeyWorkstationSiteId, request.site_id()));
      std::string site_name;
      if (GetSiteName(request.site_id(), site_name)) {
        update_fields.append(kvp(kKeySiteName, site_name));
      }
    }
    if (update_fields.view().empty()) {
      return true;
    }
    const auto filter = make_document(kvp(kKeyId, bsoncxx::oid(request.id())));
    const auto update = make_document(kvp("$set", update_fields.extract()));
    const auto result = collection.update_one(filter.view(), update.view());
    return result && result->matched_count() > 0;
  } catch (const std::exception &e) {
    LOG(ERROR) << "UpdateUser failed: " << e.what();
    return false;
  }
}

bool MongodbHelper::DeleteUser(const std::string &user_id) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClUserInfo];
    const auto result = collection.delete_one(
        make_document(kvp(kKeyId, bsoncxx::oid(user_id))));
    return result && result->deleted_count() > 0;
  } catch (const std::exception &e) {
    LOG(ERROR) << "DeleteUser failed: " << e.what();
    return false;
  }
}

bool MongodbHelper::GetSiteName(const std::string &site_id,
                                std::string &site_name) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClSiteInfo];
    const auto doc =
        collection.find_one(make_document(kvp(kKeyId, bsoncxx::oid(site_id))));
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

}  // namespace greenseer
