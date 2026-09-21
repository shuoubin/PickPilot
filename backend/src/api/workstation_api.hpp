#pragma once

#include "auth/auth_context.hpp"
#include "db/server_dao.hpp"
#include "db/site_dao.hpp"
#include "db/update_version_dao.hpp"
#include "db/workstation_dao.hpp"
#include "http/proto_json.hpp"
#include "mqtt/mqtt_client.hpp"
#include "threading/task_pool.hpp"
#include "workstation_http.pb.h"

namespace greenseer {

// /api/workstation* 与 /api/necessi/* 路由注册：工位数据库操作在 agent 侧执行
// （agent 写站点本地库，agent-mongodb-sync 同步上云），后端仅校验 + 按主题
// MQTT 命令转发：删除/更新按 workstation_id 主题下发（由当前托管该工位的
// agent 订阅执行），创建按 server 主题下发到指定服务器；无人订阅时 60s 超时
// 返回 502。版本更新记录由后端在 deploy 成功后写入云端 necessi.update_version。
class WorkstationApi {
 public:
  WorkstationApi(crow::SimpleApp &app, ProtoJsonResponder &responder,
                 WorkstationDao &workstation_dao, ServerDao &server_dao,
                 SiteDao &site_dao, MqttClient &mqtt_client,
                 UpdateVersionDao &update_version_dao, TaskPool &long_op_pool);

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
  ServerDao &server_dao_;
  SiteDao &site_dao_;
  MqttClient &mqtt_client_;
  UpdateVersionDao &update_version_dao_;
  TaskPool &long_op_pool_;
};

}  // namespace greenseer
