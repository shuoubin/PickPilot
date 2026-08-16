#include "workstation_api.hpp"

#include "server_mqtt.pb.h"
#include "validation/ascii_validation.hpp"

namespace greenseer {

namespace {

constexpr std::chrono::milliseconds kWorkstationTimeout =
    std::chrono::seconds(60);

// 非 admin 只能操作自己场地的工位（对齐 server_api 的 CanAccessServer）
bool CanAccessSite(const AuthContext &auth, const std::string &site_id) {
  if (auth.IsAdmin()) {
    return true;
  }
  return auth.site_id.has_value() && *auth.site_id == site_id;
}

}  // namespace

WorkstationApi::WorkstationApi(crow::SimpleApp &app,
                               ProtoJsonResponder &responder,
                               ServerDao &server_dao, SiteDao &site_dao,
                               MqttClient &mqtt_client)
    : app_(app),
      responder_(responder),
      server_dao_(server_dao),
      site_dao_(site_dao),
      mqtt_client_(mqtt_client) {}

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
  if (ContainsNonAscii(req.name())) {
    res.set_message("工位名称不能包含非ASCII字符");
    return crow::status::BAD_REQUEST;
  }
  if (!CanAccessSite(auth, req.site_id())) {
    res.set_message("无权访问该场地");
    return crow::status::FORBIDDEN;
  }

  // 定位托管该 VIP 的服务器，经其 agent 下发（数据库操作在 agent 本地库执行）
  ServerInfo master;
  if (!server_dao_.FindMasterServerForVipInSite(req.site_id(), req.vip(), "",
                                                master)) {
    res.set_message("未找到托管该VIP的服务器");
    return crow::status::NOT_FOUND;
  }

  CreateWorkstationMqttRequest mqtt_req;
  mqtt_req.set_name(req.name());
  mqtt_req.set_vip(req.vip());
  mqtt_req.set_site_id(req.site_id());
  mqtt_req.set_production_code(req.production_code());
  mqtt_req.set_workstation_number(req.workstation_number());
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
  auto reply = mqtt_client_.Request(req.site_id(), master.id(), mqtt_request,
                                    kWorkstationTimeout);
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
  if (req.site_id().empty()) {
    res.set_message("字段site_id不能为空");
    return crow::status::BAD_REQUEST;
  }
  if (req.vip().empty()) {
    res.set_message("字段vip不能为空");
    return crow::status::BAD_REQUEST;
  }
  if (!CanAccessSite(auth, req.site_id())) {
    res.set_message("无权访问该场地");
    return crow::status::FORBIDDEN;
  }

  ServerInfo master;
  if (!server_dao_.FindMasterServerForVipInSite(req.site_id(), req.vip(), "",
                                                master)) {
    res.set_message("未找到托管该VIP的服务器");
    return crow::status::NOT_FOUND;
  }

  ServerMqttRequest mqtt_request;
  mqtt_request.mutable_delete_workstation_mqtt()->set_workstation_id(
      req.workstation_id());
  auto reply = mqtt_client_.Request(req.site_id(), master.id(), mqtt_request,
                                    kWorkstationTimeout);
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

void WorkstationApi::Register() {
  CROW_ROUTE((app_), "/api/workstation")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedPostHandler<CreateWorkstationHttpRequest,
                                        CreateWorkstationHttpResponse>(
            responder_, req,
            [this](const AuthContext &auth,
                   const CreateWorkstationHttpRequest &request,
                   CreateWorkstationHttpResponse &response) {
              return CreateWorkstationHandler(auth, request, response);
            });
      });

  CROW_ROUTE((app_), "/api/workstation/delete")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedPostHandler<DeleteWorkstationHttpRequest,
                                        DeleteWorkstationHttpResponse>(
            responder_, req,
            [this](const AuthContext &auth,
                   const DeleteWorkstationHttpRequest &request,
                   DeleteWorkstationHttpResponse &response) {
              return DeleteWorkstationHandler(auth, request, response);
            });
      });
}

}  // namespace greenseer
