#pragma once

#include <mongocxx/pool.hpp>

#include "device_http.pb.h"
#include "site_dao.hpp"

namespace greenseer {

// device_info 集合的读写；site_dao 用于读取时 join 填充 site_name。
// 校验规则（见 README-device-manager.md §3.2）：
//   服务器设备必填 ek_pub + ek_pub_sha（sha256 核对 + 未压缩 SPKI），
//   机械臂必填 necessi_fanuc_id，字段与 device_type 不匹配的请求拒绝。
class DeviceDao {
 public:
  DeviceDao(mongocxx::pool &pool, SiteDao &site_dao);

  bool List(ListDeviceHttpResponse &response,
            std::optional<std::string_view> site_id = std::nullopt);
  bool Create(const CreateDeviceHttpRequest &request,
              CreateDeviceHttpResponse &response);
  bool Update(const UpdateDeviceHttpRequest &request,
              UpdateDeviceHttpResponse &response);
  bool Delete(const DeleteDeviceHttpRequest &request,
              DeleteDeviceHttpResponse &response);
  // 按 id 查设备（api 层做场地权限校验用）
  bool GetById(const std::string &device_id, DeviceInfo &device);

 private:
  mongocxx::pool &pool_;
  SiteDao &site_dao_;
};

}  // namespace greenseer
