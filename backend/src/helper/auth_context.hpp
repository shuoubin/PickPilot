#pragma once

#include <optional>
#include <string>

#include "user.pb.h"

namespace greenseer {

struct AuthContext {
  std::string user_id;
  std::string username;
  UserRole role = USER_ROLE_UNSPECIFIED;
  std::optional<std::string> site_id;

  bool IsAdmin() const { return role == USER_ROLE_ADMIN; }

  bool CanWrite() const { return IsAdmin(); }
};

}  // namespace greenseer
