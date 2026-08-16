#pragma once

#include <string>

#include "auth/auth_context.hpp"

namespace greenseer {

// 非 admin 只能操作自己场地的资源（对齐 server_api 的 CanAccessServer）
inline bool CanAccessSite(const AuthContext &auth, const std::string &site_id) {
  if (auth.IsAdmin()) {
    return true;
  }
  return auth.site_id.has_value() && *auth.site_id == site_id;
}

}  // namespace greenseer
