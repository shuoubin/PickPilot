#include "report_ws_api.hpp"

#include <absl/log/log.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>

#include "auth/auth_context.hpp"
#include "auth/auth_helper.hpp"
#include "crow/app.h"
#include "crow/http_request.h"
#include "crow/websocket.h"
#include "http/proto_json.hpp"
#include "mqtt/topic_util.hpp"
#include "server_status_http.pb.h"
#include "server_status_mqtt.pb.h"

namespace greenseer {

namespace {

// admin 全量；场地用户仅本场地；site_id 缺失/空 → 不匹配任何主题
// （不是"全放行"，避免空值等同通配的坑）。
bool MatchesFilter(const AuthContext &auth, std::string_view topic) {
  if (auth.IsAdmin()) {
    return true;
  }
  if (!auth.site_id.has_value() || auth.site_id->empty()) {
    return false;
  }
  const auto site = net::mqtt::ServerReportTopicSite(topic);
  return site.has_value() && *site == *auth.site_id;
}

// MQTT 上报 → HTTP 推送消息转换；PAYLOAD_NOT_SET 返回空串（调用方跳过）。
std::string BuildPushJson(ProtoJsonResponder &responder,
                          const std::string &topic,
                          const ServerReport &report) {
  ServerStatusPush push;
  push.set_topic(topic);
  switch (report.payload_case()) {
    case ServerReport::kServerInfo: {
      const auto &src = report.server_info();
      auto *dst = push.mutable_server_info();
      dst->set_ip(src.ip());
      dst->set_agent_version(src.agent_version());
      dst->set_status(src.status());
      *dst->mutable_vip_configs() = src.vip_configs();
      *dst->mutable_vips() = src.vips();
      break;
    }
    case ServerReport::kCpuReport:
      push.mutable_cpu_report()->set_usage(report.cpu_report().usage());
      break;
    case ServerReport::kMemoryReport:
      push.mutable_memory_report()->set_total_bytes(
          report.memory_report().total_bytes());
      push.mutable_memory_report()->set_used_bytes(
          report.memory_report().used_bytes());
      break;
    case ServerReport::kDiskReport:
      push.mutable_disk_report()->set_total_bytes(
          report.disk_report().total_bytes());
      push.mutable_disk_report()->set_used_bytes(
          report.disk_report().used_bytes());
      break;
    case ServerReport::kContainersReport: {
      auto *dst = push.mutable_containers_report();
      for (const auto &container : report.containers_report().containers()) {
        auto *item = dst->add_containers();
        item->set_name(container.name());
        item->set_status(container.status());
      }
      break;
    }
    default:
      return {};
  }
  return responder.Json(push);
}

}  // namespace

ReportWsApi::ReportWsApi(crow::SimpleApp &app, ProtoJsonResponder &responder)
    : app_(app), responder_(responder) {}

void ReportWsApi::Register() {
  CROW_WEBSOCKET_ROUTE((app_), "/api/ws/reports")
      .onaccept([](const crow::request &req, void **userdata) {
        // cookie JWT 校验，失败拒绝握手（浏览器表现为连接错误）
        auto auth = ParseAuthCookie(req);
        if (!auth.has_value()) {
          LOG(WARNING) << "Report WS rejected: bad or missing auth cookie, "
                          "remote_ip="
                       << req.remote_ip_address;
          return false;
        }
        // 经 userdata 传递到 onopen（onaccept→onopen 同线程串行，无竞争）；
        // 若连接在 onopen 前夭折，onclose 兜底释放。unique_ptr 负责在
        // 槽位边界转移所有权，回收端同样用 unique_ptr 接管。
        *userdata = std::make_unique<AuthContext>(std::move(*auth)).release();
        return true;
      })
      .onopen([this](crow::websocket::connection &conn) { OnOpen(conn); })
      .onclose([this](crow::websocket::connection &conn,
                      const std::string &reason,
                      uint16_t code) { OnClose(conn, reason, code); })
      .onerror(
          [](crow::websocket::connection & /*conn*/, const std::string &msg) {
            LOG(WARNING) << "Report WS error: " << msg;
          });
  // 不注册 onmessage：本通道为单向推送，crow 对未注册 handler 的消息直接丢弃。
}

void ReportWsApi::OnOpen(crow::websocket::connection &conn) {
  // 用 unique_ptr 接管 onaccept 经 userdata 传来的堆对象（所有权转移点），
  // 值移入 registry_ 后剩空壳由析构释放，无裸 delete。
  std::unique_ptr<AuthContext> auth(
      static_cast<AuthContext *>(conn.userdata()));
  conn.userdata(nullptr);
  if (!auth) {
    LOG(ERROR) << "Report WS opened without userdata, closing";
    conn.close("internal error");
    return;
  }
  const int role = static_cast<int>(auth->role);

  size_t replay_frames = 0;
  {
    std::lock_guard const lock(mutex_);
    // 快照重放 + 入 registry + 发送，全部在持锁临界区内完成。
    // 为什么必须在锁内 send_text：send_text 只是 asio::post 入队，
    // 若在锁外发送，可能被并发 Broadcast 的帧插队，导致旧快照晚于新实时帧
    // 到达（旧值覆盖新值——status 的 ONLINE/OFFLINE 会持续错误直到下次变化）。
    // 持锁期间完成的 post 保证任何晚于此连接的 Broadcast 帧都排在其后
    // （同一 io_context 队列 FIFO）；早于此连接的 Broadcast 帧其值已包含在
    // 快照拷贝中（同一把锁串行化），内容一致，重复无害。
    for (const auto &[topic, json] : snapshot_) {
      if (!MatchesFilter(*auth, topic)) {
        continue;
      }
      conn.send_text(json);
      ++replay_frames;
    }
    registry_.emplace(&conn, std::move(*auth));  // 所有权迁入 registry_
  }
  LOG(INFO) << "Report WS opened, remote_ip=" << conn.get_remote_ip()
            << ", role=" << role << ", replay_frames=" << replay_frames;
}

void ReportWsApi::OnClose(crow::websocket::connection &conn,
                          const std::string &reason, uint16_t code) {
  {
    // 先持锁 erase：Broadcast 持锁遍历期间连接对象必然存活
    // （crow 的 check_destroy 先调 close_handler_ 再 remove_websocket），
    // erase 后 Broadcast 不可能再触碰该连接/AuthContext。
    std::lock_guard const lock(mutex_);
    registry_.erase(&conn);
  }
  // 兜底：onopen 未执行时 userdata 仍持有 AuthContext（accept 后异常路径）；
  // unique_ptr 接管并析构释放（正常路径下 userdata 已被 onopen 清空）
  std::unique_ptr<AuthContext> const auth(
      static_cast<AuthContext *>(conn.userdata()));
  conn.userdata(nullptr);
  LOG(INFO) << "Report WS closed, remote_ip=" << conn.get_remote_ip()
            << ", code=" << code << ", reason=" << reason;
}

void ReportWsApi::Broadcast(const std::string &topic,
                            const ServerReport &report) {
  std::lock_guard const lock(mutex_);
  // 快照缓存总是更新（新连接重放依赖），与过滤无关
  const std::string json = BuildPushJson(responder_, topic, report);
  if (json.empty()) {
    return;  // 空 oneof 上报：不缓存、不推送
  }
  snapshot_[topic] = json;
  if (registry_.empty()) {
    return;  // 无在线连接：仅缓存，等连接到来时重放
  }

  for (const auto &[conn, auth] : registry_) {
    if (MatchesFilter(auth, topic)) {
      // send_text 内部 post 到 io_context 并带弱引用守卫（crow
      // websocket.h：send_data → post(WeakWrappedMessage)），连接已销毁
      // 则为 no-op；持锁调用保证调用点连接必然存活（见 OnClose 的
      // 销毁顺序注释），paho 回调线程上调用安全。
      conn->send_text(json);
    }
  }
}

}  // namespace greenseer
