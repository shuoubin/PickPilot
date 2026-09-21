#pragma once

#include "auth/auth_context.hpp"
#include "container_http.pb.h"
#include "db/workstation_dao.hpp"
#include "http/proto_json.hpp"
#include "mqtt/mqtt_client.hpp"
#include "server_mqtt.pb.h"
#include "threading/task_pool.hpp"

namespace greenseer {

// /api/workstation/container/* 路由注册：容器命令按 workstation_id 经 MQTT
// 工位主题路由（/greenseer/v1/<site_id>/server/<workstation_id>/request），
// 后端按 workstation_id 查云端库定位 site_id 做权限校验，由当前托管该工位
// （keepalived 持有其 VIP）的 agent 订阅执行；无人订阅时 60s 超时返回 502
class ContainerApi {
 public:
  ContainerApi(crow::SimpleApp &app, ProtoJsonResponder &responder,
               WorkstationDao &workstation_dao, MqttClient &mqtt_client,
               TaskPool &long_op_pool);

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
  WorkstationDao &workstation_dao_;
  MqttClient &mqtt_client_;
  TaskPool &long_op_pool_;
};

}  // namespace greenseer
