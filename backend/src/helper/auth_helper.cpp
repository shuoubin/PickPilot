// trunk-ignore-all(clang-tidy/cppcoreguidelines-pro-type-reinterpret-cast):
// OpenSSL HMAC API requires byte buffers
#include "auth_helper.hpp"

#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/rand.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <sstream>
#include <string_view>
#include <vector>

#include "absl/log/log.h"
#include "crow/utility.h"

namespace greenseer {

namespace {

constexpr int kPbkdf2Iterations = 100000;
constexpr int kSaltBytes = 16;
constexpr int kHashBytes = 32;
constexpr int kDefaultJwtExpiryHours = 24;
constexpr std::string_view kHexDigits = "0123456789abcdef";

bool IsNonEmptyEnv(const char *value) {
  return value != nullptr && *value != '\0';
}

std::string GetJwtSecret() {
  const char *secret = std::getenv("JWT_SECRET");
  if (IsNonEmptyEnv(secret)) {
    return secret;
  }
  return "greenseer-dev-secret-change-me";
}

int GetJwtExpiryHours() {
  const char *hours = std::getenv("JWT_EXPIRY_HOURS");
  if (!IsNonEmptyEnv(hours)) {
    return kDefaultJwtExpiryHours;
  }
  return std::atoi(hours);
}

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

std::string Base64UrlEncode(const std::string &input) {
  std::string encoded = crow::utility::base64encode(input, input.size());
  for (auto &character : encoded) {
    if (character == '+') {
      character = '-';
    } else if (character == '/') {
      character = '_';
    }
  }
  while (!encoded.empty() && encoded.back() == '=') {
    encoded.pop_back();
  }
  return encoded;
}

std::string Base64UrlDecode(const std::string &input) {
  std::string padded = input;
  while (padded.size() % 4 != 0) {
    padded.push_back('=');
  }
  for (auto &character : padded) {
    if (character == '-') {
      character = '+';
    } else if (character == '_') {
      character = '/';
    }
  }
  return crow::utility::base64decode(padded, padded.size());
}

std::string HmacSha256(const std::string &message, const std::string &secret) {
  std::vector<unsigned char> digest(EVP_MAX_MD_SIZE);
  unsigned int digest_len = 0;
  if (HMAC(EVP_sha256(), secret.data(), static_cast<int>(secret.size()),
           reinterpret_cast<const unsigned char *>(message.data()),
           message.size(), digest.data(), &digest_len) == nullptr) {
    return {};
  }
  return std::string(reinterpret_cast<char *>(digest.data()),
                     static_cast<size_t>(digest_len));
}

std::vector<std::string> SplitJwt(const std::string &token) {
  std::vector<std::string> parts;
  size_t start = 0;
  while (start < token.size()) {
    const size_t dot = token.find('.', start);
    if (dot == std::string::npos) {
      parts.push_back(token.substr(start));
      break;
    }
    parts.push_back(token.substr(start, dot - start));
    start = dot + 1;
  }
  return parts;
}

std::string ExtractJsonStringField(const std::string &json,
                                   std::string_view field) {
  const std::string key = std::string("\"") + std::string(field) + "\"";
  const auto key_pos = json.find(key);
  if (key_pos == std::string::npos) {
    return {};
  }
  const auto colon = json.find(':', key_pos + key.size());
  if (colon == std::string::npos) {
    return {};
  }
  const auto quote_start = json.find('"', colon + 1);
  if (quote_start == std::string::npos) {
    return {};
  }
  const auto quote_end = json.find('"', quote_start + 1);
  if (quote_end == std::string::npos) {
    return {};
  }
  return json.substr(quote_start + 1, quote_end - quote_start - 1);
}

int64_t ExtractJsonNumberField(const std::string &json,
                               std::string_view field) {
  const std::string key = std::string("\"") + std::string(field) + "\"";
  const auto key_pos = json.find(key);
  if (key_pos == std::string::npos) {
    return 0;
  }
  const auto colon = json.find(':', key_pos + key.size());
  if (colon == std::string::npos) {
    return 0;
  }
  size_t pos = colon + 1;
  while (pos < json.size() &&
         std::isspace(static_cast<unsigned char>(json.at(pos))) != 0) {
    ++pos;
  }
  return std::strtoll(json.substr(pos).c_str(), nullptr, 10);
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
  const auto iat =
      std::chrono::duration_cast<std::chrono::seconds>(now.time_since_epoch())
          .count();
  const auto exp = iat + static_cast<int64_t>(GetJwtExpiryHours()) * 3600;

  const std::string header = R"({"alg":"HS256","typ":"JWT"})";
  std::ostringstream payload;
  payload << R"({"sub":")" << ctx.user_id << R"(","username":")" << ctx.username
          << R"(","role":)" << static_cast<int>(ctx.role) << R"(,"iat":)" << iat
          << R"(,"exp":)" << exp;
  if (ctx.site_id.has_value() && !ctx.site_id->empty()) {
    payload << R"(,"site_id":")" << *ctx.site_id << '"';
  }
  payload << "}";

  const std::string encoded_header = Base64UrlEncode(header);
  const std::string encoded_payload = Base64UrlEncode(payload.str());
  const std::string signing_input = encoded_header + "." + encoded_payload;
  const std::string signature =
      Base64UrlEncode(HmacSha256(signing_input, GetJwtSecret()));
  return signing_input + "." + signature;
}

std::optional<AuthContext> AuthHelper::VerifyToken(const std::string &token) {
  const auto parts = SplitJwt(token);
  if (parts.size() != 3) {
    return std::nullopt;
  }

  const std::string signing_input = parts[0] + "." + parts[1];
  const std::string expected_signature =
      Base64UrlEncode(HmacSha256(signing_input, GetJwtSecret()));
  if (parts[2] != expected_signature) {
    LOG(WARNING) << "JWT signature mismatch";
    return std::nullopt;
  }

  const std::string payload_json = Base64UrlDecode(parts[1]);
  const int64_t exp = ExtractJsonNumberField(payload_json, "exp");
  const auto now = std::chrono::duration_cast<std::chrono::seconds>(
                       std::chrono::system_clock::now().time_since_epoch())
                       .count();
  if (exp > 0 && now > exp) {
    LOG(WARNING) << "JWT expired";
    return std::nullopt;
  }

  AuthContext ctx;
  ctx.user_id = ExtractJsonStringField(payload_json, "sub");
  ctx.username = ExtractJsonStringField(payload_json, "username");
  ctx.role =
      static_cast<UserRole>(ExtractJsonNumberField(payload_json, "role"));

  const std::string site_id = ExtractJsonStringField(payload_json, "site_id");
  if (!site_id.empty()) {
    ctx.site_id = site_id;
  }

  if (ctx.user_id.empty() || ctx.username.empty() ||
      ctx.role == USER_ROLE_UNSPECIFIED) {
    return std::nullopt;
  }

  return ctx;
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
