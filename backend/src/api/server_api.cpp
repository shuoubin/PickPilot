#include "server_api.hpp"

#include "ascii_validation.hpp"

ABSL_DECLARE_FLAG(std::string, necessi_jihu_username);
ABSL_DECLARE_FLAG(std::string, necessi_jihu_password);

namespace greenseer {

namespace {

constexpr std::string_view kNecessiJihuPrefix =
    "registry.jihulab.com/yincheng/necessi/release";
constexpr std::string_view kNecessiJihuRegistry = "registry.jihulab.com";
constexpr std::string_view kUrlJihuAuth =
    "https://jihulab.com/jwt/"
    "auth?service=container_registry&scope=repository:yincheng/necessi/"
    "release:pull";
constexpr std::string_view kUrlJihuTagList =
    "https://registry.jihulab.com/v2/yincheng/necessi/release/tags/list";
constexpr int64_t kHttpTimeoutSeconds = 10;

constexpr std::chrono::milliseconds kListVersionsTimeout =
    std::chrono::seconds(60);
constexpr std::chrono::milliseconds kPullVersionTimeout =
    std::chrono::seconds(600);
constexpr std::chrono::milliseconds kDeployVipTimeout =
    std::chrono::seconds(60);
constexpr std::chrono::milliseconds kSleepWakeTimeout =
    std::chrono::seconds(120);

using UniquePtrCurl = std::unique_ptr<CURL, decltype(&curl_easy_cleanup)>;

size_t ImageVersionWriteFunction(void *contents, size_t size, size_t nmemb,
                                 void *userp) {
  static_cast<std::string *>(userp)->append(static_cast<char *>(contents),
                                            size * nmemb);
  return size * nmemb;
}

bool IsStringMatchVersionPattern(std::string_view ver) {
  if (ver.empty()) {
    return false;
  }
  char last{};
  for (const auto chr : ver) {
    if (chr == '.') {
      if (last == '.') {
        return false;
      }
    } else if (chr < '0' || chr > '9') {
      return false;
    }
    last = chr;
  }
  return ver.front() != '.' && ver.back() != '.';
}

// 从极狐仓库拉取远程版本列表；失败返回 false
bool RequestRemoteVersions(std::vector<std::string> &versions) {
  UniquePtrCurl const curl{curl_easy_init(), curl_easy_cleanup};
  if (!curl) {
    LOG(ERROR) << "curl_easy_init failed";
    return false;
  }

  const auto username = absl::GetFlag(FLAGS_necessi_jihu_username);
  const auto password = absl::GetFlag(FLAGS_necessi_jihu_password);
  if (username.empty() || password.empty()) {
    LOG(ERROR) << "JihuLab username and password are not set";
    return false;
  }

  std::string response;

  curl_easy_setopt(curl.get(), CURLOPT_URL, kUrlJihuAuth.data());
  curl_easy_setopt(curl.get(), CURLOPT_USERNAME, username.data());
  curl_easy_setopt(curl.get(), CURLOPT_PASSWORD, password.data());
  curl_easy_setopt(curl.get(), CURLOPT_WRITEFUNCTION,
                   ImageVersionWriteFunction);
  curl_easy_setopt(curl.get(), CURLOPT_WRITEDATA, &response);
  curl_easy_setopt(curl.get(), CURLOPT_TIMEOUT, kHttpTimeoutSeconds);

  CURLcode ret = curl_easy_perform(curl.get());
  if (ret != CURLE_OK) {
    LOG(ERROR) << "Request failed: " << kUrlJihuAuth
               << ", CURL error: " << curl_easy_strerror(ret);
    return false;
  }

  std::string auth{"Authorization: Bearer "};
  try {
    const bsoncxx::document::value doc = bsoncxx::from_json(response);
    auth.append(doc["token"].get_string().value);
  } catch (const std::exception &e) {
    LOG(ERROR) << "Exception: " << e.what();
    return false;
  }

  curl_easy_reset(curl.get());
  response.clear();
  curl_easy_setopt(curl.get(), CURLOPT_URL, kUrlJihuTagList.data());
  curl_easy_setopt(curl.get(), CURLOPT_WRITEFUNCTION,
                   ImageVersionWriteFunction);
  curl_easy_setopt(curl.get(), CURLOPT_WRITEDATA, &response);
  curl_easy_setopt(curl.get(), CURLOPT_TIMEOUT, kHttpTimeoutSeconds);
  curl_slist *const headers = curl_slist_append(nullptr, auth.c_str());
  curl_easy_setopt(curl.get(), CURLOPT_HTTPHEADER, headers);
  ret = curl_easy_perform(curl.get());
  curl_slist_free_all(headers);
  if (ret != CURLE_OK) {
    LOG(ERROR) << "Request failed: " << kUrlJihuTagList
               << ", CURL error: " << curl_easy_strerror(ret);
    return false;
  }

  try {
    const bsoncxx::document::value doc = bsoncxx::from_json(response);
    for (const auto &tag : doc["tags"].get_array().value) {
      const auto tag_str = tag.get_string().value;
      if (IsStringMatchVersionPattern(tag_str)) {
        versions.emplace_back(tag_str);
      }
    }
  } catch (const std::exception &e) {
    LOG(ERROR) << "Exception: " << e.what();
    return false;
  }
  return true;
}

std::string MakeDockerAuthJson() {
  using bsoncxx::builder::basic::kvp;
  const auto doc = bsoncxx::builder::basic::make_document(
      kvp("username", absl::GetFlag(FLAGS_necessi_jihu_username)),
      kvp("password", absl::GetFlag(FLAGS_necessi_jihu_password)),
      kvp("serveraddress", kNecessiJihuRegistry.data()));
  return bsoncxx::to_json(doc);
}

bool IsAgentResultAcceptable(int32_t code) {
  return code == 0 ||
         code == static_cast<int32_t>(crow::status::PARTIAL_CONTENT);
}

// Rules mirrored in frontend/src/utils/vipValidation.ts
bool ValidateVipLastOctet(const std::string &virtual_ip, std::string &message) {
  const auto last_dot = virtual_ip.rfind('.');
  if (last_dot == std::string::npos || last_dot + 1 >= virtual_ip.size()) {
    message = "虚拟IP格式无效";
    return false;
  }
  const std::string last_octet_str = virtual_ip.substr(last_dot + 1);
  if (last_octet_str.empty() ||
      !std::all_of(last_octet_str.begin(), last_octet_str.end(),
                   [](unsigned char character) {
                     return std::isdigit(character) != 0;
                   })) {
    message = "虚拟IP格式无效";
    return false;
  }
  const int last_octet = std::stoi(last_octet_str);
  if (last_octet != 10 && last_octet != 11) {
    message = "虚拟IP末位仅允许 10 或 11";
    return false;
  }
  return true;
}

bool ValidateVipConfig(const VipConfig &config, std::string &message) {
  if (config.role() == VIP_ROLE_UNSPECIFIED) {
    return true;
  }
  if (config.virtual_ip().empty()) {
    message = "虚拟IP不能为空";
    return false;
  }
  if (!ValidateVipLastOctet(config.virtual_ip(), message)) {
    return false;
  }
  if (config.interface_name().empty()) {
    message = "网卡名称不能为空";
    return false;
  }
  if (config.virtual_router_id() == 0) {
    message = "virtual_router_id不能为0";
    return false;
  }
  if (config.priority() == 0) {
    message = "priority不能为0";
    return false;
  }
  if (config.auth_pass().empty()) {
    message = "VRRP密码不能为空";
    return false;
  }
  if (config.router_id().empty()) {
    message = "router_id不能为空";
    return false;
  }
  if (config.prefix_len() == 0) {
    message = "prefix_len不能为0";
    return false;
  }
  return true;
}

bool ValidateVipConfigs(
    const google::protobuf::RepeatedPtrField<VipConfig> &configs,
    std::string &message) {
  int master_count = 0;
  std::unordered_set<std::string> virtual_ips;
  std::unordered_set<uint32_t> router_ids;
  for (const auto &config : configs) {
    if (config.role() == VIP_ROLE_UNSPECIFIED) {
      continue;
    }
    if (!ValidateVipConfig(config, message)) {
      return false;
    }
    if (config.role() == VIP_ROLE_MASTER) {
      ++master_count;
    }
    if (!virtual_ips.insert(config.virtual_ip()).second) {
      message = "虚拟IP重复: " + config.virtual_ip();
      return false;
    }
    if (!router_ids.insert(config.virtual_router_id()).second) {
      message = "virtual_router_id重复: " +
                std::to_string(config.virtual_router_id());
      return false;
    }
  }
  if (master_count > 1) {
    message = "每台服务器最多只能配置 1 个Master VIP";
    return false;
  }
  return true;
}

struct ResolvedServer {
  ServerInfo info;
  crow::status status{crow::status::INTERNAL_SERVER_ERROR};
  std::string message;
};

ResolvedServer ResolveServer(ServerDao &dao, const std::string &id) {
  ResolvedServer result;
  if (id.empty()) {
    result.message = "字段id不能为空";
    result.status = crow::status::BAD_REQUEST;
    return result;
  }
  if (!dao.GetById(id, result.info)) {
    result.message = "服务器不存在";
    result.status = crow::status::NOT_FOUND;
    return result;
  }
  result.status = crow::status::OK;
  return result;
}

bool CanAccessServer(const AuthContext &auth, const ServerInfo &server) {
  if (auth.IsAdmin()) {
    return true;
  }
  return auth.site_id.has_value() && *auth.site_id == server.site_id();
}

}  // namespace

ServerApi::ServerApi(crow::SimpleApp &app, ProtoJsonResponder &responder,
                     ServerDao &server_dao, SiteDao &site_dao,
                     MqttClient &mqtt_client)
    : app_(app),
      responder_(responder),
      server_dao_(server_dao),
      site_dao_(site_dao),
      mqtt_client_(mqtt_client) {}

crow::status ServerApi::ListServerHandler(const AuthContext &auth,
                                          ListServersHttpResponse &res) {
  if (!server_dao_.List(res, SiteFilterFor(auth))) {
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  return crow::status::OK;
}

crow::status ServerApi::CreateServerHandler(const AuthContext & /*auth*/,
                                            const CreateServerHttpRequest &req,
                                            CreateServerHttpResponse &res) {
  if (req.ip().empty()) {
    res.set_message("创建服务器时必须提供有效的IP");
    return crow::status::BAD_REQUEST;
  }
  if (req.site_id().empty()) {
    res.set_message("创建服务器时必须选择场地");
    return crow::status::BAD_REQUEST;
  }
  if (ContainsNonAscii(req.name())) {
    res.set_message("服务器名称不能包含非ASCII字符");
    return crow::status::BAD_REQUEST;
  }

  std::string site_name;
  if (!site_dao_.GetName(req.site_id(), site_name)) {
    res.set_message("场地不存在");
    return crow::status::BAD_REQUEST;
  }

  if (!server_dao_.Create(req, site_name, res)) {
    return crow::status::BAD_REQUEST;
  }
  return crow::status::CREATED;
}

crow::status ServerApi::DeleteServerHandler(const AuthContext & /*auth*/,
                                            const DeleteServerHttpRequest &req,
                                            DeleteServerHttpResponse &res) {
  if (req.id().empty()) {
    res.set_message("服务器ID不能为空");
    return crow::status::BAD_REQUEST;
  }
  if (!server_dao_.Delete(req, res)) {
    return crow::status::BAD_REQUEST;
  }
  return crow::status::NO_CONTENT;
}

crow::status ServerApi::ListServerVersionsHandler(
    const AuthContext &auth, const ListServerVersionsHttpRequest &req,
    ListServerVersionsHttpResponse &res) {
  const auto resolved = ResolveServer(server_dao_, req.id());
  if (resolved.status != crow::status::OK) {
    res.set_message(resolved.message);
    return resolved.status;
  }
  if (!CanAccessServer(auth, resolved.info)) {
    res.set_message("无权访问该服务器");
    return crow::status::FORBIDDEN;
  }

  std::string remote_message;
  bool remote_failed = false;
  std::vector<std::string> remote_versions;
  if (!RequestRemoteVersions(remote_versions)) {
    remote_failed = true;
    remote_message = "获取远程镜像列表失败";
  }

  // version -> is_local；本地存在时覆盖为 true
  std::map<std::string, bool> versions;
  for (auto &version : remote_versions) {
    versions.emplace(std::move(version), false);
  }

  std::string local_message;
  bool local_failed = false;
  ServerMqttRequest mqtt_request;
  mqtt_request.mutable_list_necessi_version();
  auto reply = mqtt_client_.Request(resolved.info.site_id(), req.id(),
                                    mqtt_request, kListVersionsTimeout);
  if (!reply) {
    local_failed = true;
    local_message = "获取本地镜像列表超时";
  } else if (reply->payload_case() != ServerMqttResponse::kListNecessiVersion) {
    local_failed = true;
    local_message = "agent响应异常";
  } else {
    const auto &local = reply->list_necessi_version();
    if (local.http_response().status_code() != 0 &&
        local.http_response().status_code() != 200) {
      local_failed = true;
      local_message = local.http_response().message().empty()
                          ? "获取本地镜像列表失败"
                          : local.http_response().message();
    } else {
      for (const auto &version : local.version()) {
        versions[version] = true;
      }
    }
  }

  if (remote_failed && local_failed) {
    res.set_message(remote_message + "；" + local_message);
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  if (remote_failed) {
    res.set_message(remote_message);
  } else if (local_failed) {
    res.set_message(local_message);
  }
  for (const auto &[version, is_local] : versions) {
    auto *item = res.add_versions();
    item->set_version(version);
    item->set_is_local(is_local);
  }
  return crow::status::OK;
}

crow::status ServerApi::PullServerVersionHandler(
    const AuthContext & /*auth*/, const PullServerVersionHttpRequest &req,
    PullServerVersionHttpResponse &res) {
  if (req.version().empty() || !IsStringMatchVersionPattern(req.version())) {
    res.set_message("版本号格式无效");
    return crow::status::BAD_REQUEST;
  }
  const auto resolved = ResolveServer(server_dao_, req.id());
  if (resolved.status != crow::status::OK) {
    res.set_message(resolved.message);
    return resolved.status;
  }

  const std::string auth_json = MakeDockerAuthJson();
  const std::string auth_base64 =
      crow::utility::base64encode(auth_json, auth_json.size());
  ServerMqttRequest mqtt_request;
  auto *pull = mqtt_request.mutable_pull_necessi_version();
  pull->set_version(req.version());
  pull->set_auth_json(auth_base64);

  auto reply = mqtt_client_.Request(resolved.info.site_id(), req.id(),
                                    mqtt_request, kPullVersionTimeout);
  if (!reply) {
    res.set_message("拉取镜像超时");
    return crow::status::BAD_GATEWAY;
  }
  if (reply->payload_case() != ServerMqttResponse::kPullNecessiVersion) {
    res.set_message("agent响应异常");
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  const auto &result = reply->pull_necessi_version();
  if (result.status_code() != 200) {
    res.set_message(result.message().empty() ? "拉取镜像失败"
                                             : result.message());
    return crow::status::BAD_GATEWAY;
  }
  return crow::status::OK;
}

crow::status ServerApi::UpdateServerSettingsHandler(
    const AuthContext & /*auth*/, const UpdateServerSettingsHttpRequest &req,
    UpdateServerSettingsHttpResponse &res) {
  if (req.id().empty()) {
    res.set_message("字段id不能为空");
    return crow::status::BAD_REQUEST;
  }

  std::string message;
  if (!ValidateVipConfigs(req.vip_configs(), message)) {
    res.set_message(message);
    return crow::status::BAD_REQUEST;
  }

  ServerInfo server_info;
  if (!server_dao_.GetById(req.id(), server_info)) {
    res.set_message("服务器不存在");
    return crow::status::NOT_FOUND;
  }

  for (const auto &config : req.vip_configs()) {
    if (config.role() != VIP_ROLE_MASTER) {
      continue;
    }
    ServerInfo existing_master;
    if (server_dao_.FindMasterServerForVipInSite(server_info.site_id(),
                                                 config.virtual_ip(), req.id(),
                                                 existing_master)) {
      res.set_message("站点已有" + config.virtual_ip() +
                      "的Master服务器: " + existing_master.name());
      return crow::status::CONFLICT;
    }
  }

  if (!server_dao_.UpdateServerVipConfig(req.id(), req.vip_configs())) {
    res.set_message("保存VIP配置失败");
    return crow::status::INTERNAL_SERVER_ERROR;
  }

  // 重新读取保存后的配置并下发 agent
  ServerInfo updated_info;
  if (!server_dao_.GetById(req.id(), updated_info)) {
    res.set_message("服务器不存在");
    return crow::status::NOT_FOUND;
  }

  ServerMqttRequest mqtt_request;
  *mqtt_request.mutable_update_vip_config()->mutable_vip_configs() =
      updated_info.vip_configs();
  auto reply = mqtt_client_.Request(updated_info.site_id(), req.id(),
                                    mqtt_request, kDeployVipTimeout);
  if (!reply) {
    res.set_message("下发VIP配置超时");
    return crow::status::BAD_GATEWAY;
  }
  if (reply->payload_case() != ServerMqttResponse::kUpdateVipConfig) {
    res.set_message("agent响应异常");
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  const auto &result = reply->update_vip_config();
  if (!IsAgentResultAcceptable(result.status_code())) {
    res.set_message(result.message());
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  res.set_message(result.message().empty() ? "VIP配置已保存"
                                           : result.message());
  return crow::status::OK;
}

crow::status ServerApi::ServerSleepHandler(const AuthContext & /*auth*/,
                                           const ServerSleepHttpRequest &req,
                                           ServerSleepHttpResponse &res) {
  const auto resolved = ResolveServer(server_dao_, req.id());
  if (resolved.status != crow::status::OK) {
    res.set_message(resolved.message);
    return resolved.status;
  }

  ServerMqttRequest mqtt_request;
  mqtt_request.mutable_server_sleep();
  auto reply = mqtt_client_.Request(resolved.info.site_id(), req.id(),
                                    mqtt_request, kSleepWakeTimeout);
  if (!reply) {
    res.set_message("休眠操作超时");
    return crow::status::BAD_GATEWAY;
  }
  if (reply->payload_case() != ServerMqttResponse::kServerSleep) {
    res.set_message("agent响应异常");
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  const auto &result = reply->server_sleep();
  if (!IsAgentResultAcceptable(result.status_code())) {
    res.set_message(result.message());
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  res.set_message(result.message());
  res.set_status(ServerState::SERVER_STATE_SLEEPING);
  return crow::status::OK;
}

crow::status ServerApi::ServerWakeHandler(const AuthContext & /*auth*/,
                                          const ServerWakeHttpRequest &req,
                                          ServerWakeHttpResponse &res) {
  const auto resolved = ResolveServer(server_dao_, req.id());
  if (resolved.status != crow::status::OK) {
    res.set_message(resolved.message);
    return resolved.status;
  }

  ServerMqttRequest mqtt_request;
  mqtt_request.mutable_server_wake();
  auto reply = mqtt_client_.Request(resolved.info.site_id(), req.id(),
                                    mqtt_request, kSleepWakeTimeout);
  if (!reply) {
    res.set_message("唤醒操作超时");
    return crow::status::BAD_GATEWAY;
  }
  if (reply->payload_case() != ServerMqttResponse::kServerWake) {
    res.set_message("agent响应异常");
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  const auto &result = reply->server_wake();
  if (!IsAgentResultAcceptable(result.status_code())) {
    res.set_message(result.message());
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  res.set_message(result.message());
  res.set_status(ServerState::SERVER_STATE_ONLINE);
  return crow::status::OK;
}

void ServerApi::Register() {
  CROW_ROUTE((app_), "/api/servers")
  ([this](const crow::request &req) {
    return AuthenticatedGetHandler<ListServersHttpResponse>(
        responder_, req,
        [this](const AuthContext &auth, ListServersHttpResponse &response) {
          return ListServerHandler(auth, response);
        });
  });

  CROW_ROUTE((app_), "/api/server")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedAdminPostHandler<CreateServerHttpRequest,
                                             CreateServerHttpResponse>(
            responder_, req,
            [this](const AuthContext &auth,
                   const CreateServerHttpRequest &request,
                   CreateServerHttpResponse &response) {
              return CreateServerHandler(auth, request, response);
            });
      });

  CROW_ROUTE((app_), "/api/server/delete")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedAdminPostHandler<DeleteServerHttpRequest,
                                             DeleteServerHttpResponse>(
            responder_, req,
            [this](const AuthContext &auth,
                   const DeleteServerHttpRequest &request,
                   DeleteServerHttpResponse &response) {
              return DeleteServerHandler(auth, request, response);
            });
      });

  CROW_ROUTE((app_), "/api/server/versions")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedPostHandler<ListServerVersionsHttpRequest,
                                        ListServerVersionsHttpResponse>(
            responder_, req, false,
            [this](const AuthContext &auth,
                   const ListServerVersionsHttpRequest &request,
                   ListServerVersionsHttpResponse &response) {
              return ListServerVersionsHandler(auth, request, response);
            });
      });

  CROW_ROUTE((app_), "/api/server/versions/pull")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedAdminPostHandler<PullServerVersionHttpRequest,
                                             PullServerVersionHttpResponse>(
            responder_, req,
            [this](const AuthContext &auth,
                   const PullServerVersionHttpRequest &request,
                   PullServerVersionHttpResponse &response) {
              return PullServerVersionHandler(auth, request, response);
            });
      });

  CROW_ROUTE((app_), "/api/server/settings")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedAdminPostHandler<UpdateServerSettingsHttpRequest,
                                             UpdateServerSettingsHttpResponse>(
            responder_, req,
            [this](const AuthContext &auth,
                   const UpdateServerSettingsHttpRequest &request,
                   UpdateServerSettingsHttpResponse &response) {
              return UpdateServerSettingsHandler(auth, request, response);
            });
      });

  CROW_ROUTE((app_), "/api/server/sleep")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedAdminPostHandler<ServerSleepHttpRequest,
                                             ServerSleepHttpResponse>(
            responder_, req,
            [this](const AuthContext &auth,
                   const ServerSleepHttpRequest &request,
                   ServerSleepHttpResponse &response) {
              return ServerSleepHandler(auth, request, response);
            });
      });

  CROW_ROUTE((app_), "/api/server/wake")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedAdminPostHandler<ServerWakeHttpRequest,
                                             ServerWakeHttpResponse>(
            responder_, req,
            [this](const AuthContext &auth,
                   const ServerWakeHttpRequest &request,
                   ServerWakeHttpResponse &response) {
              return ServerWakeHandler(auth, request, response);
            });
      });
}

}  // namespace greenseer
