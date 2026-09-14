#include "server_api.hpp"

#include <absl/log/log.h>
#include <crow/app.h>
#include <crow/common.h>
#include <crow/http_request.h>
#include <crow/json.h>
#include <crow/utility.h>
#include <google/protobuf/repeated_ptr_field.h>

#include <chrono>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "auth/auth_context.hpp"
#include "auth/auth_helper.hpp"
#include "db/agent_update_dao.hpp"
#include "db/server_dao.hpp"
#include "db/site_dao.hpp"
#include "http/proto_json.hpp"
#include "http/registry_client.hpp"
#include "http/vip_validation.hpp"
#include "mqtt/mqtt_client.hpp"
#include "mqtt/result_code.hpp"
#include "server_http.pb.h"
#include "server_mqtt.pb.h"
#include "server_util.pb.h"
#include "validation/ascii_validation.hpp"
#include "validation/version_util.hpp"

namespace greenseer {

namespace {

constexpr std::chrono::milliseconds kListVersionsTimeout =
    std::chrono::seconds(60);
constexpr std::chrono::milliseconds kPullVersionTimeout =
    std::chrono::seconds(600);
constexpr std::chrono::milliseconds kDeployVipTimeout =
    std::chrono::seconds(60);
constexpr std::chrono::milliseconds kSleepWakeTimeout =
    std::chrono::seconds(120);
constexpr std::chrono::milliseconds kUpdateAgentTimeout =
    std::chrono::seconds(600);
constexpr std::chrono::milliseconds kGetAgentConfigTimeout =
    std::chrono::seconds(60);
// 本地镜像列表是 agent 侧一次 docker 调用，短超时即可（agent 旧版/离线时
// 快速降级为远程分组 + 提示，避免版本列表卡一分钟）
constexpr std::chrono::milliseconds kListAgentVersionsTimeout =
    std::chrono::seconds(10);
constexpr uint32_t kMaxAgentUpdateVersionPageSize = 100;

// 配置三列表的轻校验（深层合法性由 daemon 在 create 时裁决，错误经
// agent 回复透传）：env 需为 KEY=VALUE，volumes 需为 host:container。
// 返回空串表示通过，否则为错误消息
// NOLINTBEGIN(bugprone-easily-swappable-parameters)
std::string ValidateAgentConfigLists(
    const google::protobuf::RepeatedPtrField<std::string> &env,
    const google::protobuf::RepeatedPtrField<std::string> &volumes) {
  for (const auto &entry : env) {
    if (entry.find('=') == std::string::npos) {
      return "env 配置项格式无效（需为 KEY=VALUE）：" + entry;
    }
  }
  for (const auto &entry : volumes) {
    if (entry.find(':') == std::string::npos) {
      return "volumes 配置项格式无效（需为 宿主机:容器）：" + entry;
    }
  }
  return {};
}
// NOLINTEND(bugprone-easily-swappable-parameters)

// 配置快照（审计用）：{"use_local_image": bool, "env": [...],
// "entrypoint": [...], "volumes": [...]}
std::string AgentConfigListsToJson(
    const google::protobuf::RepeatedPtrField<std::string> &env,
    const google::protobuf::RepeatedPtrField<std::string> &entrypoint,
    const google::protobuf::RepeatedPtrField<std::string> &volumes,
    bool use_local_image) {
  crow::json::wvalue snapshot;
  snapshot["use_local_image"] = use_local_image;
  snapshot["env"] = std::vector<std::string>(env.begin(), env.end());
  snapshot["entrypoint"] =
      std::vector<std::string>(entrypoint.begin(), entrypoint.end());
  snapshot["volumes"] =
      std::vector<std::string>(volumes.begin(), volumes.end());
  return snapshot.dump();
}

struct ResolvedServer {
  ServerInfo info;
  crow::status status{crow::status::INTERNAL_SERVER_ERROR};
  std::string message;
};

ResolvedServer ResolveServer(ServerDao &dao, const std::string &server_id) {
  ResolvedServer result;
  if (server_id.empty()) {
    result.message = "字段id不能为空";
    result.status = crow::status::BAD_REQUEST;
    return result;
  }
  if (!dao.GetById(server_id, result.info)) {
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
                     MqttClient &mqtt_client, AgentUpdateDao &agent_update_dao)
    : app_(app),
      responder_(responder),
      server_dao_(server_dao),
      site_dao_(site_dao),
      mqtt_client_(mqtt_client),
      agent_update_dao_(agent_update_dao) {}

crow::status ServerApi::ListServerHandler(const AuthContext &auth,
                                          ListServersHttpResponse &res) {
  res.set_version(GREENSSER_VERSION);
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
  // 通知告警引擎清理该服务器状态，避免其 OFFLINE 状态永久刷下线卡
  if (server_removed_callback_) {
    server_removed_callback_(req.id());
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
  if (!RegistryClient::ListRemoteVersions(remote_versions)) {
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

  const std::string auth_json = RegistryClient::MakeDockerAuthJson();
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
  if (!net::mqtt::IsCommandResultAcceptable(
          static_cast<int32_t>(result.status_code()))) {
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
  if (!net::mqtt::IsCommandResultAcceptable(
          static_cast<int32_t>(result.status_code()))) {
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
  if (!net::mqtt::IsCommandResultAcceptable(
          static_cast<int32_t>(result.status_code()))) {
    res.set_message(result.message());
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  res.set_message(result.message());
  res.set_status(ServerState::SERVER_STATE_ONLINE);
  return crow::status::OK;
}

crow::status ServerApi::ListAgentVersionsHandler(
    const AuthContext & /*auth*/, const ListAgentVersionsHttpRequest &req,
    ListAgentVersionsHttpResponse &res) {
  std::string remote_message;
  bool remote_failed = false;
  std::vector<std::string> remote_versions;
  if (!RegistryClient::ListAgentRemoteVersions(remote_versions)) {
    remote_failed = true;
    remote_message = "获取远程镜像列表失败";
  }

  // version -> is_local；本地存在的镜像覆盖为 true
  std::map<std::string, bool> versions;
  for (auto &version : remote_versions) {
    versions.emplace(std::move(version), false);
  }

  // 本地镜像：MQTT 下发 list_agent_versions 到该服务器（预置镜像/离线场景）
  std::string local_message;
  bool local_failed = false;
  const auto resolved = ResolveServer(server_dao_, req.id());
  if (resolved.status != crow::status::OK) {
    local_failed = true;
    local_message = resolved.message;
  } else {
    ServerMqttRequest mqtt_request;
    mqtt_request.mutable_list_agent_versions();
    auto reply = mqtt_client_.Request(resolved.info.site_id(), req.id(),
                                      mqtt_request, kListAgentVersionsTimeout);
    if (!reply) {
      local_failed = true;
      local_message = "获取本地镜像列表超时";
    } else if (reply->payload_case() !=
               ServerMqttResponse::kListAgentVersions) {
      local_failed = true;
      local_message = "agent响应异常";
    } else {
      const auto &local = reply->list_agent_versions();
      if (local.http_response().status_code() != crow::status::OK) {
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
  }

  if (remote_failed && local_failed) {
    res.set_message(remote_message + ";" + local_message);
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

crow::status ServerApi::UpdateAgentHandler(const AuthContext & /*auth*/,
                                           const UpdateAgentHttpRequest &req,
                                           UpdateAgentHttpResponse &res) {
  if (req.id().empty()) {
    res.set_message("字段id不能为空");
    return crow::status::BAD_REQUEST;
  }
  if (req.version().empty() || !IsStringMatchVersionPattern(req.version())) {
    res.set_message("版本号格式无效");
    return crow::status::BAD_REQUEST;
  }
  // 配置三列表轻校验（深层合法性由 daemon 在 create 时裁决，
  // 错误经 agent 回复透传）
  const std::string config_error =
      ValidateAgentConfigLists(req.env(), req.volumes());
  if (!config_error.empty()) {
    res.set_message(config_error);
    return crow::status::BAD_REQUEST;
  }
  const auto resolved = ResolveServer(server_dao_, req.id());
  if (resolved.status != crow::status::OK) {
    res.set_message(resolved.message);
    return resolved.status;
  }

  const std::string auth_json = RegistryClient::MakeGreenseerDockerAuthJson();
  const std::string auth_base64 =
      crow::utility::base64encode(auth_json, auth_json.size());
  ServerMqttRequest mqtt_request;
  auto *update = mqtt_request.mutable_update_agent();
  update->set_version(req.version());
  update->set_auth_json(auth_base64);
  for (const auto &entry : req.env()) {
    update->add_env(entry);
  }
  for (const auto &entry : req.entrypoint()) {
    update->add_entrypoint(entry);
  }
  for (const auto &entry : req.volumes()) {
    update->add_volumes(entry);
  }
  update->set_use_local_image(req.use_local_image());

  auto reply = mqtt_client_.Request(resolved.info.site_id(), req.id(),
                                    mqtt_request, kUpdateAgentTimeout);
  if (!reply) {
    res.set_message("下发版本更新命令超时");
    return crow::status::BAD_GATEWAY;
  }
  if (reply->payload_case() != ServerMqttResponse::kUpdateAgent) {
    res.set_message("agent响应异常");
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  const auto &result = reply->update_agent();
  if (result.http_response().status_code() != crow::status::OK) {
    res.set_message(result.http_response().message().empty()
                        ? "agent更新失败"
                        : result.http_response().message());
    return crow::status::BAD_GATEWAY;
  }

  // 写更新记录（含配置快照）；记录失败时更新已生效，降级返回错误
  if (!agent_update_dao_.Insert(
          req.id(), req.version(), result.previous_version(),
          AgentConfigListsToJson(req.env(), req.entrypoint(), req.volumes(),
                                 req.use_local_image()))) {
    LOG(ERROR) << "Agent updated but failed to save update record: "
               << req.id();
    res.set_message("更新已生效，但保存更新记录失败");
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  res.set_message(result.http_response().message());
  return crow::status::OK;
}

crow::status ServerApi::GetAgentConfigHandler(
    const AuthContext & /*auth*/, const GetAgentConfigHttpRequest &req,
    GetAgentConfigHttpResponse &res) {
  const auto resolved = ResolveServer(server_dao_, req.id());
  if (resolved.status != crow::status::OK) {
    res.set_message(resolved.message);
    return resolved.status;
  }

  ServerMqttRequest mqtt_request;
  mqtt_request.mutable_get_agent_config();
  auto reply = mqtt_client_.Request(resolved.info.site_id(), req.id(),
                                    mqtt_request, kGetAgentConfigTimeout);
  if (!reply) {
    res.set_message("获取agent当前配置超时");
    return crow::status::BAD_GATEWAY;
  }
  if (reply->payload_case() != ServerMqttResponse::kGetAgentConfig) {
    res.set_message("agent响应异常");
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  for (const auto &entry : reply->get_agent_config().env()) {
    res.add_env(entry);
  }
  for (const auto &entry : reply->get_agent_config().entrypoint()) {
    res.add_entrypoint(entry);
  }
  for (const auto &entry : reply->get_agent_config().volumes()) {
    res.add_volumes(entry);
  }
  return crow::status::OK;
}

crow::status ServerApi::QueryAgentUpdateVersionsHandler(
    const AuthContext & /*auth*/, const QueryAgentUpdateVersionRequest &req,
    QueryAgentUpdateVersionResponse &res) {
  if (req.page_size() == 0 ||
      req.page_size() > kMaxAgentUpdateVersionPageSize) {
    res.set_message("page_size 必须在 1~100 之间");
    return crow::status::BAD_REQUEST;
  }
  if ((req.start_time() > 0) != (req.end_time() > 0)) {
    res.set_message("start_time 与 end_time 必须成对出现");
    return crow::status::BAD_REQUEST;
  }
  if (req.start_time() > 0 && req.start_time() > req.end_time()) {
    res.set_message("start_time 不能晚于 end_time");
    return crow::status::BAD_REQUEST;
  }
  if (!agent_update_dao_.List(req, res)) {
    return crow::status::INTERNAL_SERVER_ERROR;
  }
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
            responder_, req,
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

  CROW_ROUTE((app_), "/api/server/agent/versions")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedAdminPostHandler<ListAgentVersionsHttpRequest,
                                             ListAgentVersionsHttpResponse>(
            responder_, req,
            [this](const AuthContext &auth,
                   const ListAgentVersionsHttpRequest &request,
                   ListAgentVersionsHttpResponse &response) {
              return ListAgentVersionsHandler(auth, request, response);
            });
      });

  CROW_ROUTE((app_), "/api/server/agent/current-config")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedAdminPostHandler<GetAgentConfigHttpRequest,
                                             GetAgentConfigHttpResponse>(
            responder_, req,
            [this](const AuthContext &auth,
                   const GetAgentConfigHttpRequest &request,
                   GetAgentConfigHttpResponse &response) {
              return GetAgentConfigHandler(auth, request, response);
            });
      });

  CROW_ROUTE((app_), "/api/server/agent/update")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedAdminPostHandler<UpdateAgentHttpRequest,
                                             UpdateAgentHttpResponse>(
            responder_, req,
            [this](const AuthContext &auth,
                   const UpdateAgentHttpRequest &request,
                   UpdateAgentHttpResponse &response) {
              return UpdateAgentHandler(auth, request, response);
            });
      });

  CROW_ROUTE((app_), "/api/server/agent/update-versions")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedAdminPostHandler<QueryAgentUpdateVersionRequest,
                                             QueryAgentUpdateVersionResponse>(
            responder_, req,
            [this](const AuthContext &auth,
                   const QueryAgentUpdateVersionRequest &request,
                   QueryAgentUpdateVersionResponse &response) {
              return QueryAgentUpdateVersionsHandler(auth, request, response);
            });
      });
}

}  // namespace greenseer
