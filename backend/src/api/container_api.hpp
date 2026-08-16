#pragma once

#include "auth/auth_context.hpp"
#include "container_http.pb.h"
#include "http/proto_json.hpp"
#include "mqtt/mqtt_client.hpp"
#include "server_mqtt.pb.h"

namespace greenseer {

// /api/workstation/container/* 路由注册：容器命令按 site_id + vip 经 MQTT VIP
// 主题路由（不做服务器定位），由 keepalived 实际持有该 VIP 的 agent 执行；
// 无人订阅时 60s 超时返回 502
class ContainerApi {
 public:
  ContainerApi(crow::SimpleApp &app, ProtoJsonResponder &responder,
               MqttClient &mqtt_client);

  void Register();

 private:
  crow::status CreateContainerHandler(const AuthContext &auth,
                                      const CreateContainerHttpRequest &req,
                                      CreateContainerHttpResponse &res);
  // start/stop/restart/remove 共用：payload_case 区分命令类型
  crow::status DefaultContainerHandler(
      ServerMqttRequest::PayloadCase payload_case, const AuthContext &auth,
      const DefaultContainerHttpRequest &req,
      DefaultContainerHttpResponse &res);

  crow::SimpleApp &app_;
  ProtoJsonResponder &responder_;
  MqttClient &mqtt_client_;
};

}  // namespace greenseer
