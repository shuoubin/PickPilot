#pragma once

#include <functional>
#include <string>

#include "auth/auth_context.hpp"
#include "db/agent_update_dao.hpp"
#include "db/server_dao.hpp"
#include "db/site_dao.hpp"
#include "http/proto_json.hpp"
#include "http/registry_client.hpp"
#include "mqtt/mqtt_client.hpp"
#include "threading/task_pool.hpp"

namespace greenseer {

// /api/server* 路由注册
class ServerApi {
 public:
  ServerApi(crow::SimpleApp &app, ProtoJsonResponder &responder,
            ServerDao &server_dao, SiteDao &site_dao, MqttClient &mqtt_client,
            AgentUpdateDao &agent_update_dao, TaskPool &long_op_pool);

  void Register();

  // 服务器删除成功后的回调（server_id）：告警引擎即时清理该服务器状态
  void SetServerRemovedCallback(
      std::function<void(const std::string &)> callback) {
    server_removed_callback_ = std::move(callback);
  }

 private:
  crow::status ListServerHandler(const AuthContext &auth,
                                 ListServersHttpResponse &res);
  crow::status CreateServerHandler(const AuthContext &auth,
                                   const CreateServerHttpRequest &req,
                                   CreateServerHttpResponse &res);
  crow::status DeleteServerHandler(const AuthContext &auth,
                                   const DeleteServerHttpRequest &req,
                                   DeleteServerHttpResponse &res);

  crow::status ListServerVersionsHandler(
      const AuthContext &auth, const ListServerVersionsHttpRequest &req,
      ListServerVersionsHttpResponse &res);
  crow::status PullServerVersionHandler(const AuthContext &auth,
                                        const PullServerVersionHttpRequest &req,
                                        PullServerVersionHttpResponse &res);
  crow::status UpdateServerSettingsHandler(
      const AuthContext &auth, const UpdateServerSettingsHttpRequest &req,
      UpdateServerSettingsHttpResponse &res);
  crow::status ServerSleepHandler(const AuthContext &auth,
                                  const ServerSleepHttpRequest &req,
                                  ServerSleepHttpResponse &res);
  crow::status ServerWakeHandler(const AuthContext &auth,
                                 const ServerWakeHttpRequest &req,
                                 ServerWakeHttpResponse &res);

  crow::status ListAgentVersionsHandler(const AuthContext &auth,
                                        const ListAgentVersionsHttpRequest &req,
                                        ListAgentVersionsHttpResponse &res);
  crow::status UpdateAgentHandler(const AuthContext &auth,
                                  const UpdateAgentHttpRequest &req,
                                  UpdateAgentHttpResponse &res);
  crow::status QueryAgentUpdateVersionsHandler(
      const AuthContext &auth, const QueryAgentUpdateVersionRequest &req,
      QueryAgentUpdateVersionResponse &res);
  crow::status GetAgentConfigHandler(const AuthContext &auth,
                                     const GetAgentConfigHttpRequest &req,
                                     GetAgentConfigHttpResponse &res);

  crow::SimpleApp &app_;
  ProtoJsonResponder &responder_;
  ServerDao &server_dao_;
  SiteDao &site_dao_;
  MqttClient &mqtt_client_;
  AgentUpdateDao &agent_update_dao_;
  TaskPool &long_op_pool_;
  RegistryClient registry_client_;
  std::function<void(const std::string &)> server_removed_callback_;
};

}  // namespace greenseer
