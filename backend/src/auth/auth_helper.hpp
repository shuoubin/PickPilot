#pragma once

#include <string>

#include "auth_context.hpp"

namespace greenseer {

class AuthHelper {
 public:
  static std::string HashPassword(const std::string &password);
  static bool VerifyPassword(std::string_view password,
                             const std::string &stored_hash);
  static std::string CreateToken(const AuthContext &ctx);
  static std::optional<AuthContext> VerifyToken(const std::string &token);
  static std::optional<AuthContext> ParseAuthHeader(
      const std::string &authorization_header);
};

// 认证相关的自由函数，供各 API 模块（api/*）复用，不依赖 Server 类。
inline std::optional<AuthContext> ParseAuthContext(const crow::request &req) {
  const auto auth_header = req.get_header_value("Authorization");
  if (auth_header.empty()) {
    return std::nullopt;
  }
  return AuthHelper::ParseAuthHeader(auth_header);
}

// 登录接口种下的认证 cookie 名（见 user_api.cpp 的 Set-Cookie）
inline constexpr std::string_view kAuthCookieName = "greenseer_token";

// 提取 Bearer token 原值（不做校验），供需要原样回种 cookie 的接口使用
inline std::string ParseBearerToken(const crow::request &req) {
  constexpr std::string_view kBearerPrefix = "Bearer ";
  const auto auth_header = req.get_header_value("Authorization");
  if (auth_header.size() <= kBearerPrefix.size() ||
      auth_header.compare(0, kBearerPrefix.size(), kBearerPrefix) != 0) {
    return "";
  }
  return auth_header.substr(kBearerPrefix.size());
}

// 从 Cookie header 提取 greenseer_token 原值（不做校验），
// 供判断 cookie 是否缺失使用
inline std::string ParseAuthCookieToken(const crow::request &req) {
  const auto cookie = req.get_header_value("Cookie");
  if (cookie.empty()) {
    return "";
  }
  const std::string prefix = std::string(kAuthCookieName) + "=";
  const size_t pos = cookie.find(prefix);
  if (pos == std::string::npos) {
    return "";
  }
  const size_t start = pos + prefix.size();
  const size_t end = cookie.find(';', start);
  return cookie.substr(
      start, end == std::string::npos ? std::string::npos : end - start);
}

// 从 Cookie header 提取 greenseer_token 并验证（供 WebSocket onaccept 使用）：
// 浏览器原生 WebSocket 无法设置 Authorization header，靠同源 cookie 认证。
inline std::optional<AuthContext> ParseAuthCookie(const crow::request &req) {
  const std::string token = ParseAuthCookieToken(req);
  if (token.empty()) {
    return std::nullopt;
  }
  return AuthHelper::VerifyToken(token);
}

// admin 返回 nullopt（不过滤）；场地用户返回自己的 site_id 用于列表过滤
inline std::optional<std::string_view> SiteFilterFor(const AuthContext &auth) {
  if (auth.IsAdmin()) {
    return std::nullopt;
  }
  if (!auth.site_id.has_value() || auth.site_id->empty()) {
    return std::string_view{};
  }
  return std::string_view{*auth.site_id};
}

}  // namespace greenseer
