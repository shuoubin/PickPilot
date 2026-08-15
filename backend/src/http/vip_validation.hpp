#pragma once

#include <string>

namespace greenseer {

// VIP 配置校验规则（与 frontend/src/utils/vipValidation.ts 保持一致），
// 校验失败时通过 message 返回中文错误信息。
bool ValidateVipLastOctet(const std::string &virtual_ip, std::string &message);
bool ValidateVipConfig(const VipConfig &config, std::string &message);
bool ValidateVipConfigs(
    const google::protobuf::RepeatedPtrField<VipConfig> &configs,
    std::string &message);

}  // namespace greenseer
