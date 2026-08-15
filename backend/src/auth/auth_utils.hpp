#pragma once

#include "auth_context.hpp"
#include "auth_helper.hpp"

// 认证相关的自由函数，供各 API 模块（api/*）复用，不依赖 Server 类。
namespace greenseer {

inline std::optional<AuthContext> ParseAuthContext(const crow::request &req) {
  const auto auth_header = req.get_header_value("Authorization");
  if (auth_header.empty()) {
    return std::nullopt;
  }
  return AuthHelper::ParseAuthHeader(auth_header);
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

inline bool EnsureWriteAccess(const AuthContext &auth) {
  return auth.CanWrite();
}

}  // namespace greenseer
