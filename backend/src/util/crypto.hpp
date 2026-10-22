#pragma once

// 设备录入相关的密码学原语（OpenSSL 实现）。
// 编码约定：ek_pub 为 base64（SPKI DER），ek_pub_sha 为十六进制。

#include <optional>
#include <string>
#include <string_view>

namespace greenseer {

// SHA-256 的十六进制形式（ek_pub_sha 核对用）
std::string Sha256Hex(std::string_view data);

// base64 解码（ek_pub 的线上编码）；失败返回 nullopt
std::optional<std::string> Base64Decode(std::string_view data);

// 校验录入的 ek.pub：可解析为 P-256 公钥，且原始 DER 中点编码为未压缩
// （设备侧恒由 ekauth_cli identity 派生，压缩点编码显式拒绝）
bool IsSupportedEkPub(std::string_view spki_der);

}  // namespace greenseer
