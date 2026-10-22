#include "device_api.hpp"

#include <optional>
#include <string>
#include <utility>

#include "api/site_access.hpp"
#include "auth/auth_context.hpp"
#include "auth/auth_helper.hpp"
#include "crow/app.h"
#include "crow/common.h"
#include "crow/http_request.h"
#include "db/device_dao.hpp"
#include "db/site_dao.hpp"
#include "device_http.pb.h"
#include "http/proto_json.hpp"

namespace greenseer {

DeviceApi::DeviceApi(crow::SimpleApp &app, ProtoJsonResponder &responder,
                     DeviceDao &device_dao, SiteDao &site_dao)
    : app_(app),
      responder_(responder),
      device_dao_(device_dao),
      site_dao_(site_dao) {}

crow::status DeviceApi::ListDeviceHandler(const AuthContext &auth,
                                          ListDeviceHttpResponse &res) {
  if (!device_dao_.List(res, SiteFilterFor(auth))) {
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  return crow::status::OK;
}

crow::status DeviceApi::CreateDeviceHandler(const AuthContext &auth,
                                            const CreateDeviceHttpRequest &req,
                                            CreateDeviceHttpResponse &res) {
  if (req.device_name().empty()) {
    res.set_message("设备名称不能为空");
    return crow::status::BAD_REQUEST;
  }
  if (req.site_id().empty()) {
    res.set_message("创建设备时必须选择场地");
    return crow::status::BAD_REQUEST;
  }
  if (!CanAccessSite(auth, req.site_id())) {
    res.set_message("无权访问该场地");
    return crow::status::FORBIDDEN;
  }

  std::string site_name;
  if (!site_dao_.GetName(req.site_id(), site_name)) {
    res.set_message("场地不存在");
    return crow::status::BAD_REQUEST;
  }

  if (!device_dao_.Create(req, site_name, res)) {
    return crow::status::BAD_REQUEST;
  }
  return crow::status::CREATED;
}

crow::status DeviceApi::UpdateDeviceHandler(const AuthContext &auth,
                                            const UpdateDeviceHttpRequest &req,
                                            UpdateDeviceHttpResponse &res) {
  if (req.id().empty()) {
    res.set_message("设备ID不能为空");
    return crow::status::BAD_REQUEST;
  }
  if (req.has_device_name() && req.device_name().empty()) {
    res.set_message("设备名称不能为空");
    return crow::status::BAD_REQUEST;
  }

  // 按设备 id 反查定位当前 site_id，做场地权限校验（与工位删除一致）
  DeviceInfo existing;
  if (!device_dao_.GetById(req.id(), existing)) {
    res.set_message("设备不存在");
    return crow::status::NOT_FOUND;
  }
  if (!CanAccessSite(auth, existing.site_id())) {
    res.set_message("无权访问该场地");
    return crow::status::FORBIDDEN;
  }

  // 改场地时校验新场地存在与访问权（不允许清空场地）
  std::optional<std::string> site_name;
  if (req.has_site_id()) {
    if (req.site_id().empty()) {
      res.set_message("场地ID不能为空");
      return crow::status::BAD_REQUEST;
    }
    if (!CanAccessSite(auth, req.site_id())) {
      res.set_message("无权访问该场地");
      return crow::status::FORBIDDEN;
    }
    std::string resolved;
    if (!site_dao_.GetName(req.site_id(), resolved)) {
      res.set_message("场地不存在");
      return crow::status::BAD_REQUEST;
    }
    site_name = std::move(resolved);
  }

  if (!device_dao_.Update(req, site_name, res)) {
    return crow::status::BAD_REQUEST;
  }
  return crow::status::OK;
}

crow::status DeviceApi::DeleteDeviceHandler(const AuthContext &auth,
                                            const DeleteDeviceHttpRequest &req,
                                            DeleteDeviceHttpResponse &res) {
  if (req.id().empty()) {
    res.set_message("设备ID不能为空");
    return crow::status::BAD_REQUEST;
  }

  DeviceInfo existing;
  if (!device_dao_.GetById(req.id(), existing)) {
    res.set_message("设备不存在");
    return crow::status::NOT_FOUND;
  }
  if (!CanAccessSite(auth, existing.site_id())) {
    res.set_message("无权访问该场地");
    return crow::status::FORBIDDEN;
  }

  if (!device_dao_.Delete(req, res)) {
    return crow::status::BAD_REQUEST;
  }
  return crow::status::OK;
}

void DeviceApi::Register() {
  CROW_ROUTE((app_), "/api/devices")
  ([this](const crow::request &req) {
    return AuthenticatedGetHandler<ListDeviceHttpResponse>(
        responder_, req,
        [this](const AuthContext &auth, ListDeviceHttpResponse &response) {
          return ListDeviceHandler(auth, response);
        });
  });

  CROW_ROUTE((app_), "/api/device")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedPostHandler<CreateDeviceHttpRequest,
                                        CreateDeviceHttpResponse>(
            responder_, req,
            [this](const AuthContext &auth,
                   const CreateDeviceHttpRequest &request,
                   CreateDeviceHttpResponse &response) {
              return CreateDeviceHandler(auth, request, response);
            });
      });

  CROW_ROUTE((app_), "/api/device/update")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedPostHandler<UpdateDeviceHttpRequest,
                                        UpdateDeviceHttpResponse>(
            responder_, req,
            [this](const AuthContext &auth,
                   const UpdateDeviceHttpRequest &request,
                   UpdateDeviceHttpResponse &response) {
              return UpdateDeviceHandler(auth, request, response);
            });
      });

  CROW_ROUTE((app_), "/api/device/delete")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedPostHandler<DeleteDeviceHttpRequest,
                                        DeleteDeviceHttpResponse>(
            responder_, req,
            [this](const AuthContext &auth,
                   const DeleteDeviceHttpRequest &request,
                   DeleteDeviceHttpResponse &response) {
              return DeleteDeviceHandler(auth, request, response);
            });
      });
}

}  // namespace greenseer
