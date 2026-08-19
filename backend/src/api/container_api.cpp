#include "container_api.hpp"

#include <crow/app.h>
#include <crow/common.h>
#include <crow/http_request.h>

#include <chrono>
#include <string>
#include <utility>

#include "api/site_access.hpp"
#include "auth/auth_context.hpp"
#include "container_http.pb.h"
#include "container_mqtt.pb.h"
#include "http/proto_json.hpp"
#include "mqtt/mqtt_client.hpp"
#include "server_mqtt.pb.h"

namespace greenseer {

namespace {

constexpr std::chrono::milliseconds kContainerTimeout =
    std::chrono::seconds(60);

// start/stop/restart/remove 的 MQTT 载荷都是 DefaultContainerMqttRequest，
// 按 payload_case 装入对应 oneof 字段
ServerMqttRequest BuildDefaultContainerRequest(
    ServerMqttRequest::PayloadCase payload_case,
    const DefaultContainerHttpRequest &req) {
  ServerMqttRequest mqtt_request;
  DefaultContainerMqttRequest *container = nullptr;
  switch (payload_case) {
    case ServerMqttRequest::kStartContainerMqtt:
      container = mqtt_request.mutable_start_container_mqtt();
      break;
    case ServerMqttRequest::kStopContainerMqtt:
      container = mqtt_request.mutable_stop_container_mqtt();
      break;
    case ServerMqttRequest::kRestartContainerMqtt:
      container = mqtt_request.mutable_restart_container_mqtt();
      break;
    case ServerMqttRequest::kRemoveContainerMqtt:
      container = mqtt_request.mutable_remove_container_mqtt();
      break;
    default:
      return mqtt_request;
  }
  container->set_container_id(req.container_id());
  return mqtt_request;
}

// 校验路由字段（site_id/vip）与场地权限；通过返回 OK，否则返回应回给调用方
// 的状态码（错误信息已填充）
template <typename Response>
crow::status ValidateRouteAndAccess(const AuthContext &auth,
                                    const std::string &site_id,
                                    const std::string &vip, Response &res) {
  if (site_id.empty()) {
    res.set_message("字段site_id不能为空");
    return crow::status::BAD_REQUEST;
  }
  if (vip.empty()) {
    res.set_message("字段vip不能为空");
    return crow::status::BAD_REQUEST;
  }
  if (!CanAccessSite(auth, site_id)) {
    res.set_message("无权访问该场地");
    return crow::status::FORBIDDEN;
  }
  return crow::status::OK;
}

}  // namespace

ContainerApi::ContainerApi(crow::SimpleApp &app, ProtoJsonResponder &responder,
                           MqttClient &mqtt_client)
    : app_(app), responder_(responder), mqtt_client_(mqtt_client) {}

crow::status ContainerApi::CreateContainerHandler(
    const AuthContext &auth, const CreateContainerHttpRequest &req,
    CreateContainerHttpResponse &res) {
  if (const auto status =
          ValidateRouteAndAccess(auth, req.site_id(), req.vip(), res);
      status != crow::status::OK) {
    return status;
  }

  // 业务字段与 CreateContainerMqttRequest 逐字段对齐，HTTP→MQTT 逐字段拷贝
  CreateContainerMqttRequest mqtt_req;
  mqtt_req.set_name(req.name());
  mqtt_req.set_image(req.image());
  for (const auto &cmd : req.cmd()) {
    mqtt_req.add_cmd(cmd);
  }
  for (const auto &env : req.env()) {
    mqtt_req.add_env(env);
  }
  for (const auto &volume : req.volumes()) {
    mqtt_req.add_volumes(volume);
  }
  for (const auto &cpus : req.cpus()) {
    mqtt_req.add_cpus(cpus);
  }
  mqtt_req.set_memory(req.memory());
  mqtt_req.set_workstation_id(req.workstation_id());
  mqtt_req.set_network(req.network());
  mqtt_req.set_gpus(req.gpus());
  mqtt_req.set_restart(req.restart());
  mqtt_req.set_shm_size(req.shm_size());

  ServerMqttRequest mqtt_request;
  *mqtt_request.mutable_create_container_mqtt() = std::move(mqtt_req);
  auto reply = mqtt_client_.Request(req.site_id(), req.vip(), mqtt_request,
                                    kContainerTimeout);
  if (!reply) {
    res.set_message("下发容器创建命令超时");
    return crow::status::BAD_GATEWAY;
  }
  if (reply->payload_case() != ServerMqttResponse::kCreateContainerMqtt) {
    res.set_message("agent响应异常");
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  const auto &result = reply->create_container_mqtt();
  if (result.http_response().status_code() == crow::status::CREATED) {
    res.set_container_id(result.container_id());
    res.set_message(result.http_response().message());
    return crow::status::CREATED;
  }
  res.set_message(result.http_response().message());
  return result.http_response().status_code() == crow::status::BAD_REQUEST
             ? crow::status::BAD_REQUEST
             : crow::status::INTERNAL_SERVER_ERROR;
}

crow::status ContainerApi::DefaultContainerHandler(
    ServerMqttRequest::PayloadCase payload_case, const AuthContext &auth,
    const DefaultContainerHttpRequest &req, DefaultContainerHttpResponse &res) {
  if (req.container_id().empty()) {
    res.set_message("容器ID不能为空");
    return crow::status::BAD_REQUEST;
  }
  if (const auto status =
          ValidateRouteAndAccess(auth, req.site_id(), req.vip(), res);
      status != crow::status::OK) {
    return status;
  }

  ServerMqttRequest mqtt_request =
      BuildDefaultContainerRequest(payload_case, req);
  auto reply = mqtt_client_.Request(req.site_id(), req.vip(), mqtt_request,
                                    kContainerTimeout);
  if (!reply) {
    res.set_message("下发容器命令超时");
    return crow::status::BAD_GATEWAY;
  }
  // 52-55 的 MQTT 响应都是 DefaultResponse，按 payload_case 校验并取对应字段
  const DefaultResponse *result = nullptr;
  switch (payload_case) {
    case ServerMqttRequest::kStartContainerMqtt:
      if (reply->payload_case() != ServerMqttResponse::kStartContainerMqtt) {
        res.set_message("agent响应异常");
        return crow::status::INTERNAL_SERVER_ERROR;
      }
      result = &reply->start_container_mqtt();
      break;
    case ServerMqttRequest::kStopContainerMqtt:
      if (reply->payload_case() != ServerMqttResponse::kStopContainerMqtt) {
        res.set_message("agent响应异常");
        return crow::status::INTERNAL_SERVER_ERROR;
      }
      result = &reply->stop_container_mqtt();
      break;
    case ServerMqttRequest::kRestartContainerMqtt:
      if (reply->payload_case() != ServerMqttResponse::kRestartContainerMqtt) {
        res.set_message("agent响应异常");
        return crow::status::INTERNAL_SERVER_ERROR;
      }
      result = &reply->restart_container_mqtt();
      break;
    case ServerMqttRequest::kRemoveContainerMqtt:
      if (reply->payload_case() != ServerMqttResponse::kRemoveContainerMqtt) {
        res.set_message("agent响应异常");
        return crow::status::INTERNAL_SERVER_ERROR;
      }
      result = &reply->remove_container_mqtt();
      break;
    default:
      res.set_message("agent响应异常");
      return crow::status::INTERNAL_SERVER_ERROR;
  }

  switch (result->status_code()) {
    case crow::status::NO_CONTENT:
    case crow::status::NOT_MODIFIED:  // start/stop 已处于目标状态，视为成功
      res.set_message(result->message());
      return crow::status::NO_CONTENT;
    case crow::status::BAD_REQUEST:
      res.set_message(result->message());
      return crow::status::BAD_REQUEST;
    default:
      res.set_message(result->message());
      return crow::status::INTERNAL_SERVER_ERROR;
  }
}

void ContainerApi::Register() {
  CROW_ROUTE((app_), "/api/workstation/container/create")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedPostHandler<CreateContainerHttpRequest,
                                        CreateContainerHttpResponse>(
            responder_, req,
            [this](const AuthContext &auth,
                   const CreateContainerHttpRequest &request,
                   CreateContainerHttpResponse &response) {
              return CreateContainerHandler(auth, request, response);
            });
      });

  CROW_ROUTE((app_), "/api/workstation/container/start")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedPostHandler<DefaultContainerHttpRequest,
                                        DefaultContainerHttpResponse>(
            responder_, req,
            [this](const AuthContext &auth,
                   const DefaultContainerHttpRequest &request,
                   DefaultContainerHttpResponse &response) {
              return DefaultContainerHandler(
                  ServerMqttRequest::kStartContainerMqtt, auth, request,
                  response);
            });
      });

  CROW_ROUTE((app_), "/api/workstation/container/stop")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedPostHandler<DefaultContainerHttpRequest,
                                        DefaultContainerHttpResponse>(
            responder_, req,
            [this](const AuthContext &auth,
                   const DefaultContainerHttpRequest &request,
                   DefaultContainerHttpResponse &response) {
              return DefaultContainerHandler(
                  ServerMqttRequest::kStopContainerMqtt, auth, request,
                  response);
            });
      });

  CROW_ROUTE((app_), "/api/workstation/container/restart")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedPostHandler<DefaultContainerHttpRequest,
                                        DefaultContainerHttpResponse>(
            responder_, req,
            [this](const AuthContext &auth,
                   const DefaultContainerHttpRequest &request,
                   DefaultContainerHttpResponse &response) {
              return DefaultContainerHandler(
                  ServerMqttRequest::kRestartContainerMqtt, auth, request,
                  response);
            });
      });

  CROW_ROUTE((app_), "/api/workstation/container/remove")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedPostHandler<DefaultContainerHttpRequest,
                                        DefaultContainerHttpResponse>(
            responder_, req,
            [this](const AuthContext &auth,
                   const DefaultContainerHttpRequest &request,
                   DefaultContainerHttpResponse &response) {
              return DefaultContainerHandler(
                  ServerMqttRequest::kRemoveContainerMqtt, auth, request,
                  response);
            });
      });
}

}  // namespace greenseer
