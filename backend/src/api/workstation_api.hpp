#pragma once

#include "auth/auth_context.hpp"
#include "db/site_dao.hpp"
#include "db/update_version_dao.hpp"
#include "db/workstation_dao.hpp"
#include "http/proto_json.hpp"
#include "mqtt/mqtt_client.hpp"
#include "workstation_http.pb.h"

namespace greenseer {

// /api/workstation* 与 /api/necessi/* 路由注册：工位数据库操作在 agent 侧执行
// （agent 写站点本地库，agent-mongodb-sync 同步上云），后端仅校验 + 按 VIP
// 主题 MQTT 命令转发（不做服务器定位，由 keepalived 实际持有该 VIP 的
// agent 执行；无人订阅时 60s 超时返回 502）。版本更新记录由后端在 deploy
// 成功后写入云端 necessi.update_version。
class WorkstationApi {
 public:
  WorkstationApi(crow::SimpleApp &app, ProtoJsonResponder &responder,
                 WorkstationDao &workstation_dao, SiteDao &site_dao,
                 MqttClient &mqtt_client, UpdateVersionDao &update_version_dao);

  void Register();

 private:
  crow::status ListWorkstationHandler(const AuthContext &auth,
                                      ListWorkstationsHttpResponse &res);
  crow::status CreateWorkstationHandler(const AuthContext &auth,
                                        const CreateWorkstationHttpRequest &req,
                                        CreateWorkstationHttpResponse &res);
  crow::status DeleteWorkstationHandler(const AuthContext &auth,
                                        const DeleteWorkstationHttpRequest &req,
                                        DeleteWorkstationHttpResponse &res);
  crow::status UpdateNecessiHandler(const AuthContext &auth,
                                    const UpdateNecessiHttpRequest &req,
                                    UpdateNecessiHttpResponse &res);
  crow::status QueryUpdateVersionsHandler(const AuthContext &auth,
                                          const QueryUpdateVersionRequest &req,
                                          QueryUpdateVersionResponse &res);

  crow::SimpleApp &app_;
  ProtoJsonResponder &responder_;
  WorkstationDao &workstation_dao_;
  SiteDao &site_dao_;
  MqttClient &mqtt_client_;
  UpdateVersionDao &update_version_dao_;
};

}  // namespace greenseer
