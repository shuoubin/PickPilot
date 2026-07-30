#pragma once

#include <optional>
#include <string>
#include <string_view>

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

}  // namespace greenseer
