#include "auth_helper.hpp"

#include <absl/flags/declare.h>
#include <absl/flags/flag.h>
#include <absl/log/log.h>
#include <jwt-cpp/traits/kazuho-picojson/defaults.h>
#include <openssl/evp.h>
#include <openssl/rand.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "auth/auth_context.hpp"
#include "picojson/picojson.h"
#include "user_http.pb.h"

ABSL_DECLARE_FLAG(std::string, jwt_secret);
ABSL_DECLARE_FLAG(int, jwt_expiry_hours);

namespace greenseer {

namespace {

constexpr int kPbkdf2Iterations = 100000;
constexpr int kSaltBytes = 16;
constexpr int kHashBytes = 32;
constexpr std::string_view kHexDigits = "0123456789abcdef";

std::string GetJwtSecret() { return absl::GetFlag(FLAGS_jwt_secret); }

int GetJwtExpiryHours() { return absl::GetFlag(FLAGS_jwt_expiry_hours); }

template <size_t N>
std::string BytesToHex(const std::array<unsigned char, N> &data) {
  std::string out;
  out.reserve(N * 2);
  for (const auto byte : data) {
    out.push_back(kHexDigits[(byte >> 4) & 0xF]);
    out.push_back(kHexDigits[byte & 0xF]);
  }
  return out;
}

bool HexToBytes(const std::string &hex, std::vector<unsigned char> &out) {
  if (hex.size() % 2 != 0) {
    return false;
  }
  out.resize(hex.size() / 2);
  for (size_t i = 0; i < out.size(); ++i) {
    const auto byte = hex.substr(i * 2, 2);
    char *end = nullptr;
    const auto value = std::strtol(byte.c_str(), &end, 16);
    if (end == nullptr || *end != '\0') {
      return false;
    }
    out[i] = static_cast<unsigned char>(value);
  }
  return true;
}

}  // namespace

std::string AuthHelper::HashPassword(const std::string &password) {
  std::array<unsigned char, kSaltBytes> salt{};
  if (RAND_bytes(salt.data(), kSaltBytes) != 1) {
    LOG(ERROR) << "RAND_bytes failed";
    return {};
  }

  std::array<unsigned char, kHashBytes> hash{};
  if (PKCS5_PBKDF2_HMAC(password.c_str(), static_cast<int>(password.size()),
                        salt.data(), kSaltBytes, kPbkdf2Iterations,
                        EVP_sha256(), kHashBytes, hash.data()) != 1) {
    LOG(ERROR) << "PKCS5_PBKDF2_HMAC failed";
    return {};
  }

  std::ostringstream oss;
  oss << "pbkdf2_sha256$" << kPbkdf2Iterations << "$" << BytesToHex(salt) << "$"
      << BytesToHex(hash);
  return oss.str();
}

bool AuthHelper::VerifyPassword(std::string_view password,
                                const std::string &stored_hash) {
  const auto first = stored_hash.find('$');
  const auto second = stored_hash.find('$', first + 1);
  const auto third = stored_hash.find('$', second + 1);
  if (first == std::string::npos || second == std::string::npos ||
      third == std::string::npos) {
    return false;
  }

  const std::string algorithm = stored_hash.substr(0, first);
  if (algorithm != "pbkdf2_sha256") {
    return false;
  }

  const int iterations =
      std::atoi(stored_hash.substr(first + 1, second - first - 1).c_str());
  const std::string salt_hex =
      stored_hash.substr(second + 1, third - second - 1);
  const std::string hash_hex = stored_hash.substr(third + 1);

  std::vector<unsigned char> salt;
  std::vector<unsigned char> expected_hash;
  if (!HexToBytes(salt_hex, salt) || !HexToBytes(hash_hex, expected_hash)) {
    return false;
  }

  std::vector<unsigned char> actual_hash(expected_hash.size());
  if (PKCS5_PBKDF2_HMAC(password.data(), static_cast<int>(password.size()),
                        salt.data(), static_cast<int>(salt.size()), iterations,
                        EVP_sha256(), static_cast<int>(actual_hash.size()),
                        actual_hash.data()) != 1) {
    return false;
  }

  if (actual_hash.size() != expected_hash.size()) {
    return false;
  }

  unsigned char diff = 0;
  for (size_t i = 0; i < actual_hash.size(); ++i) {
    diff |= actual_hash[i] ^ expected_hash[i];
  }
  return diff == 0;
}

std::string AuthHelper::CreateToken(const AuthContext &ctx) {
  const auto now = std::chrono::system_clock::now();
  auto builder =
      jwt::create()
          .set_subject(ctx.user_id)
          .set_issued_at(now)
          .set_expires_at(now + std::chrono::hours(GetJwtExpiryHours()))
          .set_payload_claim("username", jwt::claim(ctx.username))
          .set_payload_claim(
              "role",
              jwt::claim(picojson::value(static_cast<int64_t>(ctx.role))));
  if (ctx.site_id.has_value() && !ctx.site_id->empty()) {
    builder = builder.set_payload_claim("site_id", jwt::claim(*ctx.site_id));
  }
  return builder.sign(jwt::algorithm::hs256{GetJwtSecret()});
}

std::optional<AuthContext> AuthHelper::VerifyToken(const std::string &token) {
  try {
    const auto decoded = jwt::decode(token);
    jwt::verify()
        .allow_algorithm(jwt::algorithm::hs256{GetJwtSecret()})
        .verify(decoded);

    const auto payload = decoded.get_payload_json();
    AuthContext ctx;
    ctx.user_id = payload.at("sub").get<std::string>();
    ctx.username = payload.at("username").get<std::string>();
    // role 可能是 int64（PICOJSON_USE_INT64 解析的整数）或 double，都兼容
    const auto &role_value = payload.at("role");
    const int64_t role_number =
        role_value.is<int64_t>()
            ? role_value.get<int64_t>()
            : static_cast<int64_t>(role_value.get<double>());
    ctx.role = static_cast<UserRole>(role_number);

    const auto site_iter = payload.find("site_id");
    if (site_iter != payload.end() && site_iter->second.is<std::string>()) {
      ctx.site_id = site_iter->second.get<std::string>();
    }

    if (ctx.user_id.empty() || ctx.username.empty() ||
        ctx.role == USER_ROLE_UNSPECIFIED) {
      return std::nullopt;
    }
    return ctx;
  } catch (const std::exception &e) {
    LOG(WARNING) << "JWT verification failed: " << e.what();
    return std::nullopt;
  }
}

std::optional<AuthContext> AuthHelper::ParseAuthHeader(
    const std::string &authorization_header) {
  constexpr std::string_view kBearerPrefix = "Bearer ";
  if (authorization_header.size() <= kBearerPrefix.size() ||
      authorization_header.compare(0, kBearerPrefix.size(), kBearerPrefix) !=
          0) {
    return std::nullopt;
  }
  return VerifyToken(authorization_header.substr(kBearerPrefix.size()));
}

}  // namespace greenseer
