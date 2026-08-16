#pragma once

#include "auth/auth_context.hpp"
#include "db/server_dao.hpp"
#include "db/site_dao.hpp"
#include "http/proto_json.hpp"
#include "mqtt/mqtt_client.hpp"
#include "workstation_http.pb.h"

namespace greenseer {

// /api/workstation* 路由注册：工位数据库操作在 agent 侧执行（agent
// 写站点本地库， agent-mongodb-sync 同步上云），后端仅校验 + 定位托管服务器 +
// MQTT 命令转发
class WorkstationApi {
 public:
  WorkstationApi(crow::SimpleApp &app, ProtoJsonResponder &responder,
                 ServerDao &server_dao, SiteDao &site_dao,
                 MqttClient &mqtt_client);

  void Register();

 private:
  crow::status CreateWorkstationHandler(const AuthContext &auth,
                                        const CreateWorkstationHttpRequest &req,
                                        CreateWorkstationHttpResponse &res);
  crow::status DeleteWorkstationHandler(const AuthContext &auth,
                                        const DeleteWorkstationHttpRequest &req,
                                        DeleteWorkstationHttpResponse &res);

  crow::SimpleApp &app_;
  ProtoJsonResponder &responder_;
  ServerDao &server_dao_;
  SiteDao &site_dao_;
  MqttClient &mqtt_client_;
};

}  // namespace greenseer
