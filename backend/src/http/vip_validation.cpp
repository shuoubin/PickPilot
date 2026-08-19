#include "vip_validation.hpp"

#include <google/protobuf/repeated_ptr_field.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <string>
#include <unordered_set>

#include "server_util.pb.h"

namespace greenseer {

bool ValidateVipLastOctet(const std::string &virtual_ip, std::string &message) {
  const auto last_dot = virtual_ip.rfind('.');
  if (last_dot == std::string::npos || last_dot + 1 >= virtual_ip.size()) {
    message = "虚拟IP格式无效";
    return false;
  }
  const std::string last_octet_str = virtual_ip.substr(last_dot + 1);
  if (last_octet_str.empty() ||
      !std::all_of(last_octet_str.begin(), last_octet_str.end(),
                   [](unsigned char character) {
                     return std::isdigit(character) != 0;
                   })) {
    message = "虚拟IP格式无效";
    return false;
  }
  const int last_octet = std::stoi(last_octet_str);
  if (last_octet != 10 && last_octet != 11) {
    message = "虚拟IP末位仅允许 10 或 11";
    return false;
  }
  return true;
}

bool ValidateVipConfig(const VipConfig &config, std::string &message) {
  if (config.role() == VIP_ROLE_UNSPECIFIED) {
    return true;
  }
  if (config.virtual_ip().empty()) {
    message = "虚拟IP不能为空";
    return false;
  }
  if (!ValidateVipLastOctet(config.virtual_ip(), message)) {
    return false;
  }
  if (config.interface_name().empty()) {
    message = "网卡名称不能为空";
    return false;
  }
  if (config.virtual_router_id() == 0) {
    message = "virtual_router_id不能为0";
    return false;
  }
  if (config.priority() == 0) {
    message = "priority不能为0";
    return false;
  }
  if (config.auth_pass().empty()) {
    message = "VRRP密码不能为空";
    return false;
  }
  if (config.router_id().empty()) {
    message = "router_id不能为空";
    return false;
  }
  if (config.prefix_len() == 0) {
    message = "prefix_len不能为0";
    return false;
  }
  return true;
}

bool ValidateVipConfigs(
    const google::protobuf::RepeatedPtrField<VipConfig> &configs,
    std::string &message) {
  int master_count = 0;
  std::unordered_set<std::string> virtual_ips;
  std::unordered_set<uint32_t> router_ids;
  for (const auto &config : configs) {
    if (config.role() == VIP_ROLE_UNSPECIFIED) {
      continue;
    }
    if (!ValidateVipConfig(config, message)) {
      return false;
    }
    if (config.role() == VIP_ROLE_MASTER) {
      ++master_count;
    }
    if (!virtual_ips.insert(config.virtual_ip()).second) {
      message = "虚拟IP重复: " + config.virtual_ip();
      return false;
    }
    if (!router_ids.insert(config.virtual_router_id()).second) {
      message = "virtual_router_id重复: " +
                std::to_string(config.virtual_router_id());
      return false;
    }
  }
  if (master_count > 1) {
    message = "每台服务器最多只能配置 1 个Master VIP";
    return false;
  }
  return true;
}

}  // namespace greenseer
