#pragma once

#include <absl/log/log.h>

#include <atomic>
#include <cstdint>
#include <future>
#include <optional>
#include <string>
#include <utility>

#include "auth/auth_helper.hpp"
#include "threading/task_pool.hpp"

// HTTP 通用设施：protobuf <-> JSON 响应 + 各认证级别的请求处理模板。
// 所有 API 模块（api/*）复用这一套，不依赖 Server 类。
namespace greenseer {

class ProtoJsonResponder {
 public:
  ProtoJsonResponder() {
    options_.always_print_enums_as_ints = true;
    options_.preserve_proto_field_names = true;
    options_.always_print_fields_with_no_presence = true;
    // WS 推送打印选项：camelCase 字段名，与前端 protobufjs fromObject
    // 的键约定一致（HTTP API 保留原名，互不影响）
    push_options_.always_print_enums_as_ints = true;
    push_options_.always_print_fields_with_no_presence = true;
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

  // WebSocket 推送等场景：只取 proto3 JSON 字符串（camelCase 字段名，
  // 与前端 protobufjs fromObject 的键约定一致）。push_options_ 构造后
  // 只读，可从任意线程并发调用。
  std::string Json(const google::protobuf::Message &message) {
    using google::protobuf::util::MessageToJsonString;
    std::string json;
    if (!MessageToJsonString(message, &json, push_options_).ok()) {
      LOG(WARNING) << "MessageToJsonString failed";
      return {};
    }
    return json;
  }

 private:
  google::protobuf::util::JsonPrintOptions options_;
  google::protobuf::util::JsonPrintOptions push_options_;
};

// 无认证 POST；decorate 可选，在响应构建后追加处理（如登录种 Set-Cookie）
template <typename Request, typename Response>
crow::response PostHandler(
    ProtoJsonResponder &responder, const crow::request &req,
    const std::function<crow::status(const Request &, Response &)> &handler,
    const std::function<void(crow::response &)> &decorate = nullptr) {
  using google::protobuf::util::JsonStringToMessage;
  Request request;
  Response response;
  if (!JsonStringToMessage(req.body, &request).ok()) {
    return crow::response(crow::status::BAD_REQUEST);
  }

  crow::status status_code = handler(request, response);
  crow::response res = responder.Response(response, status_code);
  if (decorate) {
    decorate(res);
  }
  return res;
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

// 登录即可 GET；decorate 可选（认证成功后装饰响应，如补种 cookie）
template <typename Response>
crow::response AuthenticatedGetHandler(
    ProtoJsonResponder &responder, const crow::request &req,
    const std::function<crow::status(const AuthContext &, Response &)> &handler,
    const std::function<void(crow::response &)> &decorate = nullptr) {
  const auto auth = ParseAuthContext(req);
  if (!auth.has_value()) {
    return crow::response(crow::status::UNAUTHORIZED);
  }
  Response response;
  const crow::status status_code = handler(*auth, response);
  crow::response res = responder.Response(response, status_code);
  if (decorate) {
    decorate(res);
  }
  return res;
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

// 在途长操作并发上限：长操作只可能占住这么多 HTTP 工作线程，
// 其余线程始终可服务快速接口与 WebSocket
constexpr int64_t kMaxLongOpsInFlight = 64;

inline std::atomic<int64_t> &LongOpsInFlight() {
  static std::atomic<int64_t> counter{0};
  return counter;
}

inline bool TryAcquireLongOp() {
  auto &counter = LongOpsInFlight();
  int64_t current = counter.load(std::memory_order_relaxed);
  while (current < kMaxLongOpsInFlight) {
    if (counter.compare_exchange_weak(current, current + 1,
                                      std::memory_order_acquire)) {
      return true;
    }
  }
  return false;
}

inline void ReleaseLongOp() {
  LongOpsInFlight().fetch_sub(1, std::memory_order_release);
}

// 长操作 POST 的公共实现：认证与请求解析在 Crow 工作线程上同步完成（失败
// 立即返回），handler 派发到长操作线程池执行、当前线程等待结果（同步响应
// 模型不变，无跨线程写响应对象）。在途长操作数被 kMaxLongOpsInFlight 封顶，
// 超过时快速失败 503 而不是排队堆积——大量"目标服务器离线"的慢请求
// （MQTT 60~600s 超时、registry 阻塞）只占住固定数量的工作线程，不再
// 拖垮整个 HTTP 服务与 WebSocket
template <typename Request, typename Response>
crow::response PooledAuthenticatedPostHandlerImpl(
    ProtoJsonResponder &responder, TaskPool &pool, const crow::request &req,
    AuthContext auth,
    const std::function<crow::status(const AuthContext &, const Request &,
                                     Response &)> &handler) {
  using google::protobuf::util::JsonStringToMessage;
  Request request;
  Response response;
  if (!JsonStringToMessage(req.body, &request).ok()) {
    return crow::response(crow::status::BAD_REQUEST);
  }
  if (!TryAcquireLongOp()) {
    return crow::response(crow::status::SERVICE_UNAVAILABLE);
  }
  std::promise<crow::status> promise;
  auto future = promise.get_future();
  if (!pool.Submit(
          [&promise, &request, &response, auth = std::move(auth), handler]() {
            // 任务内异常兜底 500，不能终止 worker 线程（TaskPool 约定）
            try {
              promise.set_value(handler(auth, request, response));
            } catch (const std::exception &e) {
              LOG(ERROR) << "Pooled handler failed: " << e.what();
              promise.set_value(crow::status::INTERNAL_SERVER_ERROR);
            }
          })) {
    ReleaseLongOp();
    return crow::response(crow::status::SERVICE_UNAVAILABLE);
  }
  const crow::status status_code = future.get();
  ReleaseLongOp();
  return responder.Response(response, status_code);
}

// 登录即可 POST（长操作池化），语义与 AuthenticatedPostHandler 相同
template <typename Request, typename Response>
crow::response PooledAuthenticatedPostHandler(
    ProtoJsonResponder &responder, TaskPool &pool, const crow::request &req,
    const std::function<crow::status(const AuthContext &, const Request &,
                                     Response &)> &handler) {
  const auto auth = ParseAuthContext(req);
  if (!auth.has_value()) {
    return crow::response(crow::status::UNAUTHORIZED);
  }
  return PooledAuthenticatedPostHandlerImpl<Request, Response>(
      responder, pool, req, std::move(*auth), handler);
}

// admin 专属 POST（长操作池化），语义与 AuthenticatedAdminPostHandler 相同
template <typename Request, typename Response>
crow::response PooledAuthenticatedAdminPostHandler(
    ProtoJsonResponder &responder, TaskPool &pool, const crow::request &req,
    const std::function<crow::status(const AuthContext &, const Request &,
                                     Response &)> &handler) {
  const auto auth = ParseAuthContext(req);
  if (!auth.has_value()) {
    return crow::response(crow::status::UNAUTHORIZED);
  }
  if (!auth->IsAdmin()) {
    return crow::response(crow::status::FORBIDDEN);
  }
  return PooledAuthenticatedPostHandlerImpl<Request, Response>(
      responder, pool, req, std::move(*auth), handler);
}

}  // namespace greenseer
