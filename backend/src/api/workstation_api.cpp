#include "workstation_api.hpp"

#include <absl/log/log.h>
#include <crow/app.h>
#include <crow/common.h>
#include <crow/http_request.h>

#include <chrono>
#include <cstdint>
#include <utility>

#include "api/site_access.hpp"
#include "auth/auth_context.hpp"
#include "auth/auth_helper.hpp"
#include "db/server_dao.hpp"
#include "db/site_dao.hpp"
#include "db/update_version_dao.hpp"
#include "db/workstation_dao.hpp"
#include "http/proto_json.hpp"
#include "mqtt/mqtt_client.hpp"
#include "necessi_util.hpp"
#include "server_http.pb.h"
#include "server_mqtt.pb.h"
#include "server_util.pb.h"
#include "threading/task_pool.hpp"
#include "validation/ascii_validation.hpp"
#include "validation/version_util.hpp"
#include "workstation_http.pb.h"
#include "workstation_mqtt.pb.h"

namespace greenseer {

namespace {

constexpr std::chrono::milliseconds kWorkstationTimeout =
    std::chrono::seconds(60);

constexpr uint32_t kMaxUpdateVersionPageSize = 100;

}  // namespace

WorkstationApi::WorkstationApi(crow::SimpleApp &app,
                               ProtoJsonResponder &responder,
                               WorkstationDao &workstation_dao,
                               ServerDao &server_dao, SiteDao &site_dao,
                               MqttClient &mqtt_client,
                               UpdateVersionDao &update_version_dao,
                               TaskPool &long_op_pool)
    : app_(app),
      responder_(responder),
      workstation_dao_(workstation_dao),
      server_dao_(server_dao),
      site_dao_(site_dao),
      mqtt_client_(mqtt_client),
      update_version_dao_(update_version_dao),
      long_op_pool_(long_op_pool) {}

crow::status WorkstationApi::ListWorkstationHandler(
    const AuthContext &auth, ListWorkstationsHttpResponse &res) {
  if (!workstation_dao_.List(res, SiteFilterFor(auth))) {
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  return crow::status::OK;
}

crow::status WorkstationApi::CreateWorkstationHandler(
    const AuthContext &auth, const CreateWorkstationHttpRequest &req,
    CreateWorkstationHttpResponse &res) {
  if (req.site_id().empty()) {
    res.set_message("字段site_id不能为空");
    return crow::status::BAD_REQUEST;
  }
  if (req.vip().empty()) {
    res.set_message("创建工位时必须提供有效的vip");
    return crow::status::BAD_REQUEST;
  }
  if (req.server_id().empty()) {
    res.set_message("字段server_id不能为空");
    return crow::status::BAD_REQUEST;
  }
  if (ContainsNonAscii(req.name())) {
    res.set_message("工位名称不能包含非ASCII字符");
    return crow::status::BAD_REQUEST;
  }
  if (!CanAccessSite(auth, req.site_id())) {
    res.set_message("无权访问该场地");
    return crow::status::FORBIDDEN;
  }
  ServerInfo server_info;
  if (!server_dao_.GetById(req.server_id(), server_info)) {
    res.set_message("服务器不存在");
    return crow::status::NOT_FOUND;
  }
  if (server_info.site_id() != req.site_id()) {
    res.set_message("服务器不属于该场地");
    return crow::status::FORBIDDEN;
  }

  // vip 必须是该服务器已配置的工作站 VIP（配置校验已限定末位 10/11），
  // 否则创建的工位无人托管：agent 只按实际持有的 VIP 订阅工位命令主题，
  // 前端工位号过滤（1/2 → .10、3/4 → .11）可被绕过，这里做权威校验
  bool vip_in_server_config = false;
  for (const auto &config : server_info.vip_configs()) {
    if (!config.virtual_ip().empty() && config.virtual_ip() == req.vip()) {
      vip_in_server_config = true;
      break;
    }
  }
  if (!vip_in_server_config) {
    res.set_message("工位VIP不在该服务器的VIP配置中，无法创建工位");
    return crow::status::BAD_REQUEST;
  }

  // 按 server 主题路由，由对应 server 的 agent 执行（数据库操作在 agent
  // 本地库执行）；服务器离线无人订阅时 60s 超时返回 502
  CreateWorkstationMqttRequest mqtt_req;
  mqtt_req.set_name(req.name());
  mqtt_req.set_vip(req.vip());
  mqtt_req.set_site_id(req.site_id());
  for (const auto &env : req.envs()) {
    mqtt_req.add_envs(env);
  }
  for (const auto &param : req.params()) {
    auto *mqtt_param = mqtt_req.add_params();
    mqtt_param->set_node_name(param.node_name());
    mqtt_param->set_key(param.key());
    mqtt_param->set_value(param.value());
    mqtt_param->set_type(param.type());
  }
  if (req.has_description()) {
    mqtt_req.set_description(req.description());
  }
  if (req.has_config_json()) {
    mqtt_req.set_config_json(req.config_json());
  }
  std::string site_name = req.site_name();
  if (site_name.empty()) {
    site_dao_.GetName(req.site_id(), site_name);  // 失败则留空，agent 不写该键
  }
  mqtt_req.set_site_name(site_name);

  ServerMqttRequest mqtt_request;
  *mqtt_request.mutable_create_workstation_mqtt() = std::move(mqtt_req);
  auto reply = mqtt_client_.Request(req.site_id(), req.server_id(),
                                    mqtt_request, kWorkstationTimeout);
  if (!reply) {
    res.set_message("下发工位创建命令超时");
    return crow::status::BAD_GATEWAY;
  }
  if (reply->payload_case() != ServerMqttResponse::kCreateWorkstationMqtt) {
    res.set_message("agent响应异常");
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  const auto &result = reply->create_workstation_mqtt();
  if (result.http_response().status_code() == crow::status::CREATED) {
    res.set_workstation_id(result.workstation_id());
    res.set_message(result.http_response().message());
    return crow::status::CREATED;
  }
  res.set_message(result.http_response().message());
  return result.http_response().status_code() == crow::status::BAD_REQUEST
             ? crow::status::BAD_REQUEST
             : crow::status::INTERNAL_SERVER_ERROR;
}

crow::status WorkstationApi::DeleteWorkstationHandler(
    const AuthContext &auth, const DeleteWorkstationHttpRequest &req,
    DeleteWorkstationHttpResponse &res) {
  if (req.workstation_id().empty()) {
    res.set_message("工位ID不能为空");
    return crow::status::BAD_REQUEST;
  }
  // 按 workstation_id 查云端库定位 site_id（旧请求里的 site_id/vip 字段
  // 已废弃，不再作为路由依据）
  WorkstationDao::WorkstationInfoDoc info;
  if (!workstation_dao_.Get(req.workstation_id(), info)) {
    res.set_message("工位不存在或尚未同步上云，请稍后重试");
    return crow::status::NOT_FOUND;
  }
  if (!CanAccessSite(auth, info.site_id)) {
    res.set_message("无权访问该场地");
    return crow::status::FORBIDDEN;
  }

  // 按工位主题路由，由当前托管该工位（持有其 VIP）的 agent 执行
  ServerMqttRequest mqtt_request;
  mqtt_request.mutable_delete_workstation_mqtt()->set_workstation_id(
      req.workstation_id());
  auto reply = mqtt_client_.Request(info.site_id, req.workstation_id(),
                                    mqtt_request, kWorkstationTimeout);
  if (!reply) {
    res.set_message("下发工位删除命令超时");
    return crow::status::BAD_GATEWAY;
  }
  if (reply->payload_case() != ServerMqttResponse::kDeleteWorkstationMqtt) {
    res.set_message("agent响应异常");
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  const auto &result = reply->delete_workstation_mqtt();
  switch (result.status_code()) {
    case crow::status::NO_CONTENT:
      res.set_workstation_id(req.workstation_id());
      res.set_message(result.message());
      return crow::status::NO_CONTENT;
    case crow::status::CONFLICT:
      res.set_message(result.message());
      return crow::status::CONFLICT;
    case crow::status::BAD_REQUEST:
      res.set_message(result.message());
      return crow::status::BAD_REQUEST;
    default:
      res.set_message(result.message());
      return crow::status::INTERNAL_SERVER_ERROR;
  }
}

crow::status WorkstationApi::UpdateNecessiHandler(
    const AuthContext &auth, const UpdateNecessiHttpRequest &req,
    UpdateNecessiHttpResponse &res) {
  if (req.workstation_id().empty()) {
    res.set_message("工位ID不能为空");
    return crow::status::BAD_REQUEST;
  }
  const std::string version = req.version().empty() ? "latest" : req.version();
  if (!IsStringMatchVersionPattern(version)) {
    res.set_message("版本号格式无效");
    return crow::status::BAD_REQUEST;
  }

  WorkstationDao::WorkstationInfoDoc info;
  if (!workstation_dao_.Get(req.workstation_id(), info)) {
    res.set_message("工位不存在");
    return crow::status::NOT_FOUND;
  }
  if (!CanAccessSite(auth, info.site_id)) {
    res.set_message("无权访问该场地");
    return crow::status::FORBIDDEN;
  }

  ServerMqttRequest mqtt_request;
  auto *update = mqtt_request.mutable_update_necessi();
  update->set_workstation_id(req.workstation_id());
  update->set_version(version);
  ServerType server_type = SERVER_TYPE_NORMAL;
  {
    ServerInfo hosting_server;
    if (server_dao_.FindMasterServerForVipInSite(info.site_id, info.vip, "",
                                                 hosting_server)) {
      server_type = hosting_server.type();
    } else {
      // 回退 NORMAL 会选错镜像仓库前缀（分拣/码笼镜像不同）：查不到该
      // VIP 的 Master（如 vip_configs 未配或宿主服务器已删）必须留痕
      LOG(WARNING) << "UpdateNecessi: no master server for vip " << info.vip
                   << ", site_id=" << info.site_id
                   << ", fallback server_type=NORMAL";
    }
  }
  update->set_server_type(server_type);
  auto reply = mqtt_client_.Request(info.site_id, req.workstation_id(),
                                    mqtt_request, kWorkstationTimeout);
  if (!reply) {
    res.set_message("下发版本更新命令超时");
    return crow::status::BAD_GATEWAY;
  }
  if (reply->payload_case() != ServerMqttResponse::kUpdateNecessi) {
    res.set_message("agent响应异常");
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  const auto &result = reply->update_necessi();
  if (result.http_response().status_code() != crow::status::OK) {
    res.set_message(result.http_response().message());
    switch (result.http_response().status_code()) {
      case crow::status::NOT_FOUND:
        return crow::status::NOT_FOUND;
      case crow::status::BAD_REQUEST:
        return crow::status::BAD_REQUEST;
      default:
        return crow::status::BAD_GATEWAY;
    }
  }

  const std::string container_name =
      std::string("necessi_") + info.name + "_" + version;
  const std::string image =
      std::string(NecessiImagePrefix(server_type)) + ":" + version;
  if (!update_version_dao_.Insert(req.workstation_id(), version, container_name,
                                  image, result.previous_version())) {
    LOG(ERROR) << "Image updated but failed to save update record: "
               << req.workstation_id();
    res.set_message("镜像已更新，但保存更新记录失败");
    return crow::status::INTERNAL_SERVER_ERROR;
  }

  res.set_container_id(result.container_id());
  res.set_message(result.http_response().message());
  return crow::status::OK;
}

crow::status WorkstationApi::QueryUpdateVersionsHandler(
    const AuthContext &auth, const QueryUpdateVersionRequest &req,
    QueryUpdateVersionResponse &res) {
  QueryUpdateVersionRequest scoped = req;
  if (!auth.IsAdmin()) {
    if (!req.workstation_id().empty()) {
      WorkstationDao::WorkstationInfoDoc info;
      if (!workstation_dao_.Get(req.workstation_id(), info) ||
          !CanAccessSite(auth, info.site_id)) {
        res.set_message("无权访问该工位");
        return crow::status::FORBIDDEN;
      }
    } else if (auth.site_id.has_value() && !auth.site_id->empty()) {
      scoped.set_site_id(*auth.site_id);
    }
  }

  if (scoped.page_size() == 0 ||
      scoped.page_size() > kMaxUpdateVersionPageSize) {
    res.set_message("page_size 必须在 1~100 之间");
    return crow::status::BAD_REQUEST;
  }
  if ((scoped.start_time() > 0) != (scoped.end_time() > 0)) {
    res.set_message("start_time 与 end_time 必须成对出现");
    return crow::status::BAD_REQUEST;
  }
  if (scoped.start_time() > 0 && scoped.start_time() > scoped.end_time()) {
    res.set_message("start_time 不能晚于 end_time");
    return crow::status::BAD_REQUEST;
  }
  if (!update_version_dao_.List(scoped, res)) {
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  return crow::status::OK;
}

void WorkstationApi::Register() {
  CROW_ROUTE((app_), "/api/workstations")
  ([this](const crow::request &req) {
    return AuthenticatedGetHandler<ListWorkstationsHttpResponse>(
        responder_, req,
        [this](const AuthContext &auth,
               ListWorkstationsHttpResponse &response) {
          return ListWorkstationHandler(auth, response);
        });
  });

  // 以下路由 handler 含 MQTT 命令等待（60s 超时），经长操作线程池异步
  // 执行，慢请求不占住 HTTP/WS 工作线程
  CROW_ROUTE((app_), "/api/workstation")
      .methods("POST"_method)([this](const crow::request &req) {
        return PooledAuthenticatedPostHandler<CreateWorkstationHttpRequest,
                                              CreateWorkstationHttpResponse>(
            responder_, long_op_pool_, req,
            [this](const AuthContext &auth,
                   const CreateWorkstationHttpRequest &request,
                   CreateWorkstationHttpResponse &response) {
              return CreateWorkstationHandler(auth, request, response);
            });
      });

  CROW_ROUTE((app_), "/api/workstation/delete")
      .methods("POST"_method)([this](const crow::request &req) {
        return PooledAuthenticatedPostHandler<DeleteWorkstationHttpRequest,
                                              DeleteWorkstationHttpResponse>(
            responder_, long_op_pool_, req,
            [this](const AuthContext &auth,
                   const DeleteWorkstationHttpRequest &request,
                   DeleteWorkstationHttpResponse &response) {
              return DeleteWorkstationHandler(auth, request, response);
            });
      });

  CROW_ROUTE((app_), "/api/necessi/deploy")
      .methods("POST"_method)([this](const crow::request &req) {
        return PooledAuthenticatedPostHandler<UpdateNecessiHttpRequest,
                                              UpdateNecessiHttpResponse>(
            responder_, long_op_pool_, req,
            [this](const AuthContext &auth,
                   const UpdateNecessiHttpRequest &request,
                   UpdateNecessiHttpResponse &response) {
              return UpdateNecessiHandler(auth, request, response);
            });
      });

  CROW_ROUTE((app_), "/api/necessi/update-versions")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedPostHandler<QueryUpdateVersionRequest,
                                        QueryUpdateVersionResponse>(
            responder_, req,
            [this](const AuthContext &auth,
                   const QueryUpdateVersionRequest &request,
                   QueryUpdateVersionResponse &response) {
              return QueryUpdateVersionsHandler(auth, request, response);
            });
      });
}

}  // namespace greenseer
