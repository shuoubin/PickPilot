#include "user_api.hpp"

#include <crow/app.h>
#include <crow/common.h>
#include <crow/http_request.h>

#include <optional>
#include <string>
#include <utility>

#include "auth/auth_context.hpp"
#include "auth/auth_helper.hpp"
#include "crow/http_response.h"
#include "db/user_dao.hpp"
#include "http/proto_json.hpp"
#include "user_http.pb.h"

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

UserApi::UserApi(crow::SimpleApp &app, ProtoJsonResponder &responder,
                 UserDao &user_dao)
    : app_(app), responder_(responder), user_dao_(user_dao) {}

crow::status UserApi::LoginHandler(const LoginHttpRequest &req,
                                   LoginHttpResponse &res) {
  if (req.username().empty() || req.password().empty()) {
    res.set_message("用户名和密码不能为空");
    return crow::status::BAD_REQUEST;
  }

  UserInfo user;
  std::string password_hash;
  if (!user_dao_.GetByUsername(req.username(), user, password_hash)) {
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

crow::status UserApi::GetCurrentUserHandler(const AuthContext &auth,
                                            GetCurrentUserHttpResponse &res) {
  UserInfo user;
  if (!user_dao_.GetById(auth.user_id, user)) {
    return crow::status::NOT_FOUND;
  }
  *res.mutable_user() = std::move(user);
  return crow::status::OK;
}

crow::status UserApi::ListUsersHandler(const AuthContext & /*auth*/,
                                       ListUsersHttpResponse &res) {
  if (!user_dao_.List(res)) {
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  return crow::status::OK;
}

crow::status UserApi::CreateUserHandler(const AuthContext & /*auth*/,
                                        const CreateUserHttpRequest &req,
                                        CreateUserHttpResponse &res) {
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

  if (!user_dao_.Create(req, password_hash, res)) {
    return crow::status::BAD_REQUEST;
  }
  return crow::status::CREATED;
}

crow::status UserApi::UpdateUserHandler(const AuthContext &auth,
                                        const UpdateUserHttpRequest &req,
                                        UpdateUserHttpResponse &res) {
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

  if (!user_dao_.Update(req, password_hash)) {
    res.set_message("更新用户失败");
    return crow::status::BAD_REQUEST;
  }
  return crow::status::OK;
}

crow::status UserApi::DeleteUserHandler(const AuthContext &auth,
                                        const DeleteUserHttpRequest &req,
                                        DeleteUserHttpResponse &res) {
  if (req.id().empty()) {
    res.set_message("用户ID不能为空");
    return crow::status::BAD_REQUEST;
  }
  if (req.id() == auth.user_id) {
    res.set_message("不能删除当前登录用户");
    return crow::status::BAD_REQUEST;
  }
  if (!user_dao_.Delete(req.id())) {
    res.set_message("删除用户失败");
    return crow::status::BAD_REQUEST;
  }
  return crow::status::OK;
}

void UserApi::Register() {
  CROW_ROUTE((app_), "/api/auth/login")
      .methods("POST"_method)([this](const crow::request &req) {
        // 登录成功额外种 HttpOnly cookie，供 WebSocket 握手认证
        // （浏览器原生 WebSocket 无法设置 Authorization header）
        std::string cookie_token;
        return PostHandler<LoginHttpRequest, LoginHttpResponse>(
            responder_, req,
            [this, &cookie_token](const LoginHttpRequest &request,
                                  LoginHttpResponse &response) {
              const auto status = LoginHandler(request, response);
              if (status == crow::status::OK) {
                cookie_token = response.token();
              }
              return status;
            },
            [&cookie_token](crow::response &res) {
              if (!cookie_token.empty()) {
                res.add_header("Set-Cookie", std::string(kAuthCookieName) +
                                                 "=" + cookie_token +
                                                 "; Path=/; HttpOnly; "
                                                 "SameSite=Lax");
              }
            });
      });

  CROW_ROUTE((app_), "/api/auth/me")
  ([this](const crow::request &req) {
    // 恢复会话时把 Bearer token 原样种回 HttpOnly cookie：浏览器重开后
    // session cookie 丢失而 localStorage token 仍在，若 /me 不补种，
    // WS 握手会因无 cookie 被拒（服务器状态永远无数据、全部显示离线）。
    // 同时用响应头告知前端本次请求 cookie 缺失（配合前端重连兜底）。
    const std::string bearer_token = ParseBearerToken(req);
    const bool cookie_missing = ParseAuthCookieToken(req).empty();
    return AuthenticatedGetHandler<GetCurrentUserHttpResponse>(
        responder_, req,
        [this](const AuthContext &auth, GetCurrentUserHttpResponse &response) {
          return GetCurrentUserHandler(auth, response);
        },
        [bearer_token, cookie_missing](crow::response &res) {
          if (!bearer_token.empty()) {
            res.add_header("Set-Cookie", std::string(kAuthCookieName) + "=" +
                                             bearer_token +
                                             "; Path=/; HttpOnly; "
                                             "SameSite=Lax");
          }
          if (cookie_missing) {
            res.add_header("X-Auth-Cookie", "missing");
          }
        });
  });

  CROW_ROUTE((app_), "/api/users")
  ([this](const crow::request &req) {
    return AuthenticatedAdminGetHandler<ListUsersHttpResponse>(
        responder_, req,
        [this](const AuthContext &auth, ListUsersHttpResponse &response) {
          return ListUsersHandler(auth, response);
        });
  });

  CROW_ROUTE((app_), "/api/user")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedAdminPostHandler<CreateUserHttpRequest,
                                             CreateUserHttpResponse>(
            responder_, req,
            [this](const AuthContext &auth,
                   const CreateUserHttpRequest &request,
                   CreateUserHttpResponse &response) {
              return CreateUserHandler(auth, request, response);
            });
      });

  CROW_ROUTE((app_), "/api/user/update")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedAdminPostHandler<UpdateUserHttpRequest,
                                             UpdateUserHttpResponse>(
            responder_, req,
            [this](const AuthContext &auth,
                   const UpdateUserHttpRequest &request,
                   UpdateUserHttpResponse &response) {
              return UpdateUserHandler(auth, request, response);
            });
      });

  CROW_ROUTE((app_), "/api/user/delete")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedAdminPostHandler<DeleteUserHttpRequest,
                                             DeleteUserHttpResponse>(
            responder_, req,
            [this](const AuthContext &auth,
                   const DeleteUserHttpRequest &request,
                   DeleteUserHttpResponse &response) {
              return DeleteUserHandler(auth, request, response);
            });
      });
}

}  // namespace greenseer
