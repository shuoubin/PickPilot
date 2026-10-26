#pragma once

#include "db/device_dao.hpp"
#include "device_auth_http.pb.h"
#include "http/proto_json.hpp"

namespace greenseer {

// /api/device-auth* 路由注册：设备认证（ekauth）的登记查询。
// 调用方是设备本身（服务器 agent/ekauth_cli、机械臂），尚无用户凭证，
// 全部为无认证 GET；响应最小化（仅 registered + ek_pub），
// 不泄露 device_name/site 等内部信息。
class DeviceAuthApi {
 public:
  DeviceAuthApi(crow::SimpleApp &app, ProtoJsonResponder &responder,
                DeviceDao &device_dao);

  void Register();

 private:
  crow::status LookupServerHandler(const std::string &ek_pub_sha,
                                   LookupServerDeviceHttpResponse &res);
  crow::status LookupArmHandler(const std::string &controller_id,
                                LookupArmDeviceHttpResponse &res);

  crow::SimpleApp &app_;
  ProtoJsonResponder &responder_;
  DeviceDao &device_dao_;
};

}  // namespace greenseer
