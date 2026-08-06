#include <cstdlib>

#include "absl/log/log.h"
#include "helper/auth_helper.hpp"
#include "server.hpp"

namespace greenseer {

namespace {

AuthContext BuildAuthContextFromUser(const UserInfo &user) {
  AuthContext ctx;
  ctx.user_id = user.id();
  ctx.username = user.username();
  ctx.role = user.role();
  if (!user.site_id().empty()) {
    ctx.site_id = user.site_id();
  }
  return ctx;
}

}  // namespace

std::optional<AuthContext> Server::ParseAuthContext(const crow::request &req) {
  const auto auth_header = req.get_header_value("Authorization");
  if (auth_header.empty()) {
    return std::nullopt;
  }
  return AuthHelper::ParseAuthHeader(auth_header);
}

std::optional<std::string_view> Server::SiteFilterFor(const AuthContext &auth) {
  if (auth.IsAdmin()) {
    return std::nullopt;
  }
  if (!auth.site_id.has_value() || auth.site_id->empty()) {
    return std::string_view{};
  }
  return std::string_view{*auth.site_id};
}

bool Server::EnsureWriteAccess(const AuthContext &auth) {
  return auth.CanWrite();
}

bool Server::EnsureWorkstationAccess(const AuthContext &auth,
                                     const std::string &workstation_id) const {
  if (auth.IsAdmin()) {
    return true;
  }
  WorkstationInfo workstation;
  if (!mongodb_helper_->GetWorkstation(workstation_id, workstation)) {
    return false;
  }
  return auth.site_id.has_value() && workstation.site_id() == *auth.site_id;
}

void Server::BootstrapAdminIfNeeded() {
  int64_t user_count = 0;
  if (!mongodb_helper_->CountUsers(user_count)) {
    LOG(ERROR) << "Failed to count users";
    return;
  }
  if (user_count > 0) {
    return;
  }

  const char *username = std::getenv("BOOTSTRAP_ADMIN_USERNAME");
  const char *password = std::getenv("BOOTSTRAP_ADMIN_PASSWORD");
  if (username == nullptr || *username == '\0' || password == nullptr ||
      *password == '\0') {
    LOG(WARNING) << "User table is empty, set BOOTSTRAP_ADMIN_USERNAME and "
                    "BOOTSTRAP_ADMIN_PASSWORD to create initial admin";
    return;
  }

  CreateUserRequest request;
  request.set_username(username);
  request.set_password(password);
  request.set_role(USER_ROLE_ADMIN);

  CreateUserResponse response;
  const std::string password_hash = AuthHelper::HashPassword(password);
  if (password_hash.empty() ||
      !mongodb_helper_->CreateUser(request, password_hash, response)) {
    LOG(ERROR) << "Failed to create initial admin: " << response.message();
    return;
  }
  LOG(INFO) << "Created initial admin user: " << username;
}

crow::status Server::LoginHandler(const LoginRequest &req, LoginResponse &res) {
  if (req.username().empty() || req.password().empty()) {
    res.set_message("用户名和密码不能为空");
    return crow::status::BAD_REQUEST;
  }

  UserInfo user;
  std::string password_hash;
  if (!mongodb_helper_->GetUserByUsername(req.username(), user,
                                          password_hash)) {
    res.set_message("用户名或密码错误");
    return crow::status::UNAUTHORIZED;
  }

  if (!AuthHelper::VerifyPassword(req.password(), password_hash)) {
    res.set_message("用户名或密码错误");
    return crow::status::UNAUTHORIZED;
  }

  const AuthContext auth = BuildAuthContextFromUser(user);
  res.set_token(AuthHelper::CreateToken(auth));
  *res.mutable_user() = std::move(user);
  return crow::status::OK;
}

crow::status Server::GetCurrentUserHandler(const AuthContext &auth,
                                           GetCurrentUserResponse &res) {
  UserInfo user;
  if (!mongodb_helper_->GetUserById(auth.user_id, user)) {
    return crow::status::NOT_FOUND;
  }
  *res.mutable_user() = std::move(user);
  return crow::status::OK;
}

crow::status Server::ListUsersHandler(const AuthContext & /*auth*/,
                                      ListUsersResponse &res) {
  if (!mongodb_helper_->ListUsers(res)) {
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  return crow::status::OK;
}

crow::status Server::CreateUserHandler(const AuthContext & /*auth*/,
                                       const CreateUserRequest &req,
                                       CreateUserResponse &res) {
  if (req.username().empty() || req.password().empty()) {
    res.set_message("用户名和密码不能为空");
    return crow::status::BAD_REQUEST;
  }
  if (req.role() == USER_ROLE_UNSPECIFIED) {
    res.set_message("必须指定用户角色");
    return crow::status::BAD_REQUEST;
  }
  if (req.role() == USER_ROLE_SITE && req.site_id().empty()) {
    res.set_message("场地用户必须绑定场地");
    return crow::status::BAD_REQUEST;
  }
  if (req.role() == USER_ROLE_ADMIN && !req.site_id().empty()) {
    res.set_message("管理员不能绑定场地");
    return crow::status::BAD_REQUEST;
  }

  const std::string password_hash = AuthHelper::HashPassword(req.password());
  if (password_hash.empty()) {
    res.set_message("密码处理失败");
    return crow::status::INTERNAL_SERVER_ERROR;
  }

  if (!mongodb_helper_->CreateUser(req, password_hash, res)) {
    return crow::status::BAD_REQUEST;
  }
  return crow::status::CREATED;
}

crow::status Server::UpdateUserHandler(const AuthContext &auth,
                                       const UpdateUserRequest &req,
                                       UpdateUserResponse &res) {
  if (req.id().empty()) {
    res.set_message("用户ID不能为空");
    return crow::status::BAD_REQUEST;
  }
  if (req.id() == auth.user_id && req.has_role()) {
    res.set_message("不能修改自己的角色");
    return crow::status::BAD_REQUEST;
  }

  std::optional<std::string> password_hash;
  if (req.has_password() && !req.password().empty()) {
    password_hash = AuthHelper::HashPassword(req.password());
    if (!password_hash.has_value() || password_hash->empty()) {
      res.set_message("密码处理失败");
      return crow::status::INTERNAL_SERVER_ERROR;
    }
  }

  if (!mongodb_helper_->UpdateUser(req, password_hash)) {
    res.set_message("更新用户失败");
    return crow::status::BAD_REQUEST;
  }
  return crow::status::OK;
}

crow::status Server::DeleteUserHandler(const AuthContext &auth,
                                       const DeleteUserRequest &req,
                                       DeleteUserResponse &res) {
  if (req.id().empty()) {
    res.set_message("用户ID不能为空");
    return crow::status::BAD_REQUEST;
  }
  if (req.id() == auth.user_id) {
    res.set_message("不能删除当前登录用户");
    return crow::status::BAD_REQUEST;
  }
  if (!mongodb_helper_->DeleteUser(req.id())) {
    res.set_message("删除用户失败");
    return crow::status::BAD_REQUEST;
  }
  return crow::status::OK;
}

void Server::RegisterUserAPI() {
  CROW_ROUTE((*app_), "/api/auth/login")
      .methods("POST"_method)([this](const crow::request &req) {
        return PostHandler<LoginRequest, LoginResponse>(
            req, [this](const LoginRequest &request, LoginResponse &response) {
              return LoginHandler(request, response);
            });
      });

  CROW_ROUTE((*app_), "/api/auth/me")
  ([this](const crow::request &req) {
    return AuthenticatedGetHandler<GetCurrentUserResponse>(
        req, [this](const AuthContext &auth, GetCurrentUserResponse &response) {
          return GetCurrentUserHandler(auth, response);
        });
  });

  CROW_ROUTE((*app_), "/api/users")
  ([this](const crow::request &req) {
    const auto auth = ParseAuthContext(req);
    if (!auth.has_value()) {
      return crow::response(crow::status::UNAUTHORIZED);
    }
    if (!auth->IsAdmin()) {
      return crow::response(crow::status::FORBIDDEN);
    }
    return GetHandler<ListUsersResponse>([this](ListUsersResponse &response) {
      return ListUsersHandler(AuthContext{}, response);
    });
  });

  CROW_ROUTE((*app_), "/api/user")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedAdminPostHandler<CreateUserRequest,
                                             CreateUserResponse>(
            req,
            [this](const AuthContext &auth, const CreateUserRequest &request,
                   CreateUserResponse &response) {
              return CreateUserHandler(auth, request, response);
            });
      });

  CROW_ROUTE((*app_), "/api/user/update")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedAdminPostHandler<UpdateUserRequest,
                                             UpdateUserResponse>(
            req,
            [this](const AuthContext &auth, const UpdateUserRequest &request,
                   UpdateUserResponse &response) {
              return UpdateUserHandler(auth, request, response);
            });
      });

  CROW_ROUTE((*app_), "/api/user/delete")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedAdminPostHandler<DeleteUserRequest,
                                             DeleteUserResponse>(
            req,
            [this](const AuthContext &auth, const DeleteUserRequest &request,
                   DeleteUserResponse &response) {
              return DeleteUserHandler(auth, request, response);
            });
      });
}

}  // namespace greenseer
