#include "crypto.hpp"

#include <openssl/evp.h>
#include <openssl/types.h>
#include <openssl/x509.h>

#include <array>
#include <cstdio>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace greenseer {

namespace {

constexpr std::string_view kHexDigits = "0123456789abcdef";

// SPKI ::= SEQUENCE { algorithm SEQUENCE, subjectPublicKey BIT STRING }，
// 手工解 DER 结构确认点编码首字节为 0x04（未压缩）。
// OpenSSL 3.0 的 OSSL_PKEY_PARAM_PUB_KEY getter 输出与原始编码无关，
// 契约校验必须看原始 DER。
bool IsUncompressedSpkiDer(std::string_view der) {
  size_t pos = 0;
  if (der.size() < 3 || der[pos] != 0x30) {  // 外层 SEQUENCE tag
    return false;
  }
  pos = 1;
  if ((der[pos] & 0x80) != 0) {  // 长编码：本项目不会出现
    return false;
  }
  pos += 1;  // 进入外层 SEQUENCE 内容（algorithm SEQUENCE 在此处）
  if (pos >= der.size() || der[pos] != 0x30) {
    return false;
  }
  pos += 1;
  if ((der[pos] & 0x80) != 0) {
    return false;
  }
  pos += 1 + der[pos];  // 跳过 algorithm SEQUENCE 内容 → BIT STRING tag
  if (pos >= der.size() || der[pos] != 0x03) {
    return false;
  }
  pos += 1;
  if ((der[pos] & 0x80) != 0) {
    return false;
  }
  pos += 1;  // 跳过 BIT STRING 长度 → unused-bits 字节
  if (pos >= der.size() || der[pos] != 0x00) {  // unused bits 应为 0
    return false;
  }
  pos += 1;
  // 点载荷首字节：0x04 未压缩 / 0x02、0x03 压缩
  return pos < der.size() && der[pos] == 0x04;
}

}  // namespace

std::string Sha256Hex(std::string_view data) {
  std::array<unsigned char, 32> digest{};
  unsigned int len = 0;
  EVP_Digest(data.data(), data.size(), digest.data(), &len, EVP_sha256(),
             nullptr);
  std::string out;
  out.reserve(digest.size() * 2);
  for (const auto byte : digest) {
    out.push_back(kHexDigits[(byte >> 4) & 0xF]);
    out.push_back(kHexDigits[byte & 0xF]);
  }
  return out;
}

std::optional<std::string> Base64Decode(std::string_view data) {
  if (data.empty() || data.size() % 4 != 0) {
    return std::nullopt;
  }
  std::string out(3 * (data.size() / 4), '\0');
  // OpenSSL API 要求 unsigned char*；此处字符串字节即二进制缓冲区
  // NOLINTBEGIN(cppcoreguidelines-pro-type-reinterpret-cast)
  const int decoded_len =
      EVP_DecodeBlock(reinterpret_cast<unsigned char *>(out.data()),
                      reinterpret_cast<const unsigned char *>(data.data()),
                      static_cast<int>(data.size()));
  // NOLINTEND(cppcoreguidelines-pro-type-reinterpret-cast)
  if (decoded_len < 0) {
    return std::nullopt;
  }
  auto len = static_cast<size_t>(decoded_len);
  // EVP_DecodeBlock 的返回值包含填充字节，按输入末尾的 '=' 数量扣除
  if (data.back() == '=') {
    --len;
    if (data[data.size() - 2] == '=') {
      --len;
    }
  }
  out.resize(len);
  return out;
}

bool IsSupportedEkPub(std::string_view spki_der) {
  // 1) 可解析为公钥。d2i_PUBKEY 会推进指针，不能指向 const；
  //    OpenSSL API 要求 unsigned char*，此处字符串字节即二进制缓冲区
  // NOLINTBEGIN(cppcoreguidelines-pro-type-reinterpret-cast)
  const auto *der_pointer =
      reinterpret_cast<const unsigned char *>(spki_der.data());
  // NOLINTEND(cppcoreguidelines-pro-type-reinterpret-cast)
  std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> const key(
      // NOLINTNEXTLINE(google-runtime-int) -- d2i_PUBKEY API 要求 long
      d2i_PUBKEY(nullptr, &der_pointer, static_cast<long>(spki_der.size())),
      EVP_PKEY_free);
  if (!key) {
    return false;
  }
  // 2) 曲线为 P-256
  std::array<char, 64> group_name{};
  size_t group_len = 0;
  if (EVP_PKEY_get_group_name(key.get(), group_name.data(), group_name.size(),
                              &group_len) != 1 ||
      std::string_view(group_name.data()) != "prime256v1") {
    return false;
  }
  // 3) 契约：原始 DER 中的点编码必须为未压缩
  return IsUncompressedSpkiDer(spki_der);
}

}  // namespace greenseer
