#pragma once

#include "helper/auth_context.hpp"
#include "helper/mqtt_client.hpp"
#include "helper/proto_json.hpp"
#include "helper/server_dao.hpp"
#include "helper/site_dao.hpp"

namespace greenseer {

// /api/server* 路由注册
class ServerApi {
 public:
  ServerApi(crow::SimpleApp &app, ProtoJsonResponder &responder,
            ServerDao &server_dao, SiteDao &site_dao, MqttClient &mqtt_client);

  void Register();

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

  crow::SimpleApp &app_;
  ProtoJsonResponder &responder_;
  ServerDao &server_dao_;
  SiteDao &site_dao_;
  MqttClient &mqtt_client_;
};

}  // namespace greenseer
