#pragma once

#include "auth/auth_helper.hpp"

// HTTP 通用设施：protobuf <-> JSON 响应 + 各认证级别的请求处理模板。
// 所有 API 模块（api/*）复用这一套，不依赖 Server 类。
namespace greenseer {

class ProtoJsonResponder {
 public:
  ProtoJsonResponder() {
    options_.always_print_enums_as_ints = true;
    options_.preserve_proto_field_names = true;
    options_.always_print_fields_with_no_presence = true;
  }

  crow::response Response(const google::protobuf::Message &message,
                          int status_code = crow::status::OK) {
    using google::protobuf::util::MessageToJsonString;
    if (status_code == crow::NO_CONTENT || status_code == crow::NOT_MODIFIED) {
      return crow::response(status_code);
    }
    crow::response response(status_code);
    if (!MessageToJsonString(message, &response.body, options_).ok()) {
      return crow::response(crow::status::INTERNAL_SERVER_ERROR);
    }
    response.set_header("Content-Type", "application/json");
    return response;
  }

 private:
  google::protobuf::util::JsonPrintOptions options_;
};

// 无认证 POST
template <typename Request, typename Response>
crow::response PostHandler(
    ProtoJsonResponder &responder, const crow::request &req,
    const std::function<crow::status(const Request &, Response &)> &handler) {
  using google::protobuf::util::JsonStringToMessage;
  Request request;
  Response response;
  if (!JsonStringToMessage(req.body, &request).ok()) {
    return crow::response(crow::status::BAD_REQUEST);
  }

  crow::status status_code = handler(request, response);
  return responder.Response(response, status_code);
}

// 无认证 GET
template <typename Response>
crow::response GetHandler(
    ProtoJsonResponder &responder,
    const std::function<crow::status(Response &)> &handler) {
  Response response;
  crow::status status_code = handler(response);
  return responder.Response(response, status_code);
}

// 登录即可 GET
template <typename Response>
crow::response AuthenticatedGetHandler(
    ProtoJsonResponder &responder, const crow::request &req,
    const std::function<crow::status(const AuthContext &, Response &)>
        &handler) {
  const auto auth = ParseAuthContext(req);
  if (!auth.has_value()) {
    return crow::response(crow::status::UNAUTHORIZED);
  }
  Response response;
  const crow::status status_code = handler(*auth, response);
  return responder.Response(response, status_code);
}

// 登录即可 POST
template <typename Request, typename Response>
crow::response AuthenticatedPostHandler(
    ProtoJsonResponder &responder, const crow::request &req,
    const std::function<crow::status(const AuthContext &, const Request &,
                                     Response &)> &handler) {
  const auto auth = ParseAuthContext(req);
  if (!auth.has_value()) {
    return crow::response(crow::status::UNAUTHORIZED);
  }

  using google::protobuf::util::JsonStringToMessage;
  Request request;
  Response response;
  if (!JsonStringToMessage(req.body, &request).ok()) {
    return crow::response(crow::status::BAD_REQUEST);
  }

  const crow::status status_code = handler(*auth, request, response);
  return responder.Response(response, status_code);
}

// admin 专属 GET
template <typename Response>
crow::response AuthenticatedAdminGetHandler(
    ProtoJsonResponder &responder, const crow::request &req,
    const std::function<crow::status(const AuthContext &, Response &)>
        &handler) {
  const auto auth = ParseAuthContext(req);
  if (!auth.has_value()) {
    return crow::response(crow::status::UNAUTHORIZED);
  }
  if (!auth->IsAdmin()) {
    return crow::response(crow::status::FORBIDDEN);
  }
  Response response;
  const crow::status status_code = handler(*auth, response);
  return responder.Response(response, status_code);
}

// admin 专属 POST
template <typename Request, typename Response>
crow::response AuthenticatedAdminPostHandler(
    ProtoJsonResponder &responder, const crow::request &req,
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
  return responder.Response(response, status_code);
}

}  // namespace greenseer
