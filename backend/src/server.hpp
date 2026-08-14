#pragma once
#include "helper/auth_context.hpp"
#include "helper/auth_helper.hpp"
#include "helper/site_dao.hpp"
#include "helper/user_dao.hpp"

namespace greenseer {

constexpr int64_t kHttpTimeoutSeconds = 10;

class Server {
 public:
  Server(const std::string &mongodb_uri, int port);
  virtual ~Server();
  void Start();
  void Stop();

 private:
  std::atomic<bool> running_{false};
  std::unique_ptr<crow::SimpleApp> app_ = std::make_unique<crow::SimpleApp>();
  mongocxx::pool db_pool_;
  SiteDao site_dao_;
  UserDao user_dao_;

  google::protobuf::util::JsonPrintOptions json_print_options_;

  crow::response ResponseMessage(const google::protobuf::Message &message,
                                 int status_code = crow::status::OK);
  void RegisterRouter();
  void BootstrapAdminIfNeeded();

  static std::optional<AuthContext> ParseAuthContext(const crow::request &req);
  static std::optional<std::string_view> SiteFilterFor(const AuthContext &auth);
  static bool EnsureWriteAccess(const AuthContext &auth);

  // User API
  void RegisterUserAPI();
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

  // Site API
  void RegisterSiteAPI();
  crow::status ListSiteHandler(const AuthContext &auth,
                               GetSiteHttpResponse &res);
  crow::status CreateSiteHandler(const AuthContext &auth,
                                 const CreateSiteHttpRequest &req,
                                 CreateSiteHttpResponse &res);
  crow::status UpdateSiteHandler(const AuthContext &auth,
                                 const UpdateSiteHttpRequest &req,
                                 UpdateSiteHttpResponse &res);
  crow::status DeleteSiteHandler(const AuthContext &auth,
                                 const DeleteSiteHttpRequest &req,
                                 DeleteSiteHttpResponse &res);

  template <typename Request, typename Response>
  crow::response PostHandler(
      const crow::request &req,
      const std::function<crow::status(const Request &, Response &)> &handler);

  template <typename Response>
  crow::response GetHandler(
      const std::function<crow::status(Response &)> &handler);

  template <typename Response>
  crow::response AuthenticatedGetHandler(
      const crow::request &req,
      const std::function<crow::status(const AuthContext &, Response &)>
          &handler);

  template <typename Request, typename Response>
  crow::response AuthenticatedPostHandler(
      const crow::request &req, bool require_write,
      const std::function<crow::status(const AuthContext &, const Request &,
                                       Response &)> &handler);

  template <typename Request, typename Response>
  crow::response AuthenticatedAdminPostHandler(
      const crow::request &req,
      const std::function<crow::status(const AuthContext &, const Request &,
                                       Response &)> &handler);
};

template <typename Request, typename Response>
crow::response Server::PostHandler(
    const crow::request &req,
    const std::function<crow::status(const Request &, Response &)> &handler) {
  using google::protobuf::util::JsonStringToMessage;
  Request request;
  Response response;
  if (!JsonStringToMessage(req.body, &request).ok()) {
    return crow::response(crow::status::BAD_REQUEST);
  }

  crow::status status_code = handler(request, response);
  return ResponseMessage(response, status_code);
}

template <typename Response>
crow::response Server::GetHandler(
    const std::function<crow::status(Response &)> &handler) {
  Response response;
  crow::status status_code = handler(response);
  return ResponseMessage(response, status_code);
}

template <typename Response>
crow::response Server::AuthenticatedGetHandler(
    const crow::request &req,
    const std::function<crow::status(const AuthContext &, Response &)>
        &handler) {
  const auto auth = ParseAuthContext(req);
  if (!auth.has_value()) {
    return crow::response(crow::status::UNAUTHORIZED);
  }
  Response response;
  const crow::status status_code = handler(*auth, response);
  return ResponseMessage(response, status_code);
}

template <typename Request, typename Response>
crow::response Server::AuthenticatedPostHandler(
    const crow::request &req, bool require_write,
    const std::function<crow::status(const AuthContext &, const Request &,
                                     Response &)> &handler) {
  const auto auth = ParseAuthContext(req);
  if (!auth.has_value()) {
    return crow::response(crow::status::UNAUTHORIZED);
  }
  if (require_write && !EnsureWriteAccess(*auth)) {
    return crow::response(crow::status::FORBIDDEN);
  }

  using google::protobuf::util::JsonStringToMessage;
  Request request;
  Response response;
  if (!JsonStringToMessage(req.body, &request).ok()) {
    return crow::response(crow::status::BAD_REQUEST);
  }

  const crow::status status_code = handler(*auth, request, response);
  return ResponseMessage(response, status_code);
}

template <typename Request, typename Response>
crow::response Server::AuthenticatedAdminPostHandler(
    const crow::request &req,
    const std::function<crow::status(const AuthContext &, const Request &,
                                     Response &)> &handler) {
  const auto auth = ParseAuthContext(req);
  if (!auth.has_value()) {
    return crow::response(crow::status::UNAUTHORIZED);
  }
  if (!auth->IsAdmin()) {
    return crow::response(crow::status::FORBIDDEN);
  }

  using google::protobuf::util::JsonStringToMessage;
  Request request;
  Response response;
  if (!JsonStringToMessage(req.body, &request).ok()) {
    return crow::response(crow::status::BAD_REQUEST);
  }

  const crow::status status_code = handler(*auth, request, response);
  return ResponseMessage(response, status_code);
}

}  // namespace greenseer
