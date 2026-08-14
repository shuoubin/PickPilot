#pragma once

#include "helper/auth_context.hpp"
#include "helper/proto_json.hpp"
#include "helper/user_dao.hpp"

namespace greenseer {

// /api/auth/* 与 /api/user* 路由注册
class UserApi {
 public:
  UserApi(crow::SimpleApp &app, ProtoJsonResponder &responder,
          UserDao &user_dao);

  void Register();

 private:
  crow::status LoginHandler(const LoginHttpRequest &req,
                            LoginHttpResponse &res);
  crow::status GetCurrentUserHandler(const AuthContext &auth,
                                     GetCurrentUserHttpResponse &res);
  crow::status ListUsersHandler(const AuthContext &auth,
                                ListUsersHttpResponse &res);
  crow::status CreateUserHandler(const AuthContext &auth,
                                 const CreateUserHttpRequest &req,
                                 CreateUserHttpResponse &res);
  crow::status UpdateUserHandler(const AuthContext &auth,
                                 const UpdateUserHttpRequest &req,
                                 UpdateUserHttpResponse &res);
  crow::status DeleteUserHandler(const AuthContext &auth,
                                 const DeleteUserHttpRequest &req,
                                 DeleteUserHttpResponse &res);

  crow::SimpleApp &app_;
  ProtoJsonResponder &responder_;
  UserDao &user_dao_;
};

}  // namespace greenseer
