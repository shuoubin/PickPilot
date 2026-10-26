#pragma once

#include <mongocxx/pool.hpp>

#include "device_http.pb.h"

namespace greenseer {

// device_info 集合的读写。
// 校验规则（见 README-device-manager.md §3.2）：
//   服务器设备必填 ek_pub + ek_pub_sha（sha256 核对 + 未压缩 SPKI），
//   机械臂必填 necessi_fanuc_id，字段与 device_type 不匹配的请求拒绝。
class DeviceDao {
 public:
  explicit DeviceDao(mongocxx::pool &pool);

  bool List(ListDeviceHttpResponse &response,
            std::optional<std::string_view> site_id = std::nullopt);
  bool Create(const CreateDeviceHttpRequest &request,
              const std::string &site_name, CreateDeviceHttpResponse &response);
  // site_name：改场地时由 api 层解析好的新场地名（未改场地为 nullopt）
  bool Update(const UpdateDeviceHttpRequest &request,
              const std::optional<std::string> &site_name,
              UpdateDeviceHttpResponse &response);
  bool Delete(const DeleteDeviceHttpRequest &request,
              DeleteDeviceHttpResponse &response);
  // 按 id 查设备（api 层做场地权限校验用）
  bool GetById(const std::string &device_id, DeviceInfo &device);
  // 按 ek_pub_sha 反查服务器设备，命中返回录入的 ek_pub（设备认证查询用，
  // 点查构造时建的唯一稀疏索引）
  bool GetByEkPubSha(const std::string &ek_pub_sha, std::string &ek_pub);
  // 按 controller_id 判断机械臂是否已录入（设备认证查询用，同上点查）
  bool ExistsByControllerId(const std::string &controller_id);

 private:
  mongocxx::pool &pool_;
};

}  // namespace greenseer
