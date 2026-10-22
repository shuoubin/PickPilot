#pragma once

#include "auth/auth_context.hpp"
#include "db/device_dao.hpp"
#include "db/site_dao.hpp"
#include "http/proto_json.hpp"

namespace greenseer {

// /api/device* 路由注册
// 权限与工位一致：登录即可，非 admin 仅能操作自己场地的设备
// （列表 SiteFilterFor，增删改 CanAccessSite）。
class DeviceApi {
 public:
  DeviceApi(crow::SimpleApp &app, ProtoJsonResponder &responder,
            DeviceDao &device_dao, SiteDao &site_dao);

  void Register();

 private:
  crow::status ListDeviceHandler(const AuthContext &auth,
                                 ListDeviceHttpResponse &res);
  crow::status CreateDeviceHandler(const AuthContext &auth,
                                   const CreateDeviceHttpRequest &req,
                                   CreateDeviceHttpResponse &res);
  crow::status UpdateDeviceHandler(const AuthContext &auth,
                                   const UpdateDeviceHttpRequest &req,
                                   UpdateDeviceHttpResponse &res);
  crow::status DeleteDeviceHandler(const AuthContext &auth,
                                   const DeleteDeviceHttpRequest &req,
                                   DeleteDeviceHttpResponse &res);

  crow::SimpleApp &app_;
  ProtoJsonResponder &responder_;
  DeviceDao &device_dao_;
  SiteDao &site_dao_;
};

}  // namespace greenseer
