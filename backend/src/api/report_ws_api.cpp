#include "report_ws_api.hpp"

#include <absl/log/log.h>

#include <chrono>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "auth/auth_context.hpp"
#include "auth/auth_helper.hpp"
#include "crow/app.h"
#include "crow/http_request.h"
#include "crow/websocket.h"
#include "db/workstation_dao.hpp"
#include "http/proto_json.hpp"
#include "mqtt/topic_util.hpp"
#include "necessi_container_name.hpp"
#include "server_status_http.pb.h"
#include "server_status_mqtt.pb.h"
#include "server_util.pb.h"
#include "workstation_http.pb.h"

namespace greenseer {

namespace {

// 容器名前缀（与 agent 默认 --necessi_container_prefix 一致；后端无
// 该 flag，解析视图时固定使用）
constexpr std::string_view kNecessiContainerPrefix = "necessi_";
// 工位列表的 DB 读取 TTL（Broadcast 在 paho 回调线程同步查询）
constexpr std::chrono::seconds kWorkstationCacheTtl = std::chrono::seconds(10);

// 工位容器视图推送使用的合成主题：走同一 ServerReportTopic 契约，
// 保证 MatchesFilter 按 site_id 段过滤一致
std::string WorkstationViewTopic(std::string_view site_id) {
  return net::mqtt::ServerReportTopic(site_id, "workstations", "workstations");
}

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
        item->set_cpu_percent(container.cpu_percent());
        item->set_memory_used_bytes(container.memory_used_bytes());
        item->set_memory_limit_bytes(container.memory_limit_bytes());
      }
      break;
    }
    default:
      return {};
  }
  return responder.Json(push);
}

}  // namespace

ReportWsApi::ReportWsApi(crow::SimpleApp &app, ProtoJsonResponder &responder,
                         WorkstationDao &workstation_dao)
    : app_(app), responder_(responder), workstation_dao_(workstation_dao) {}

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
  {
    std::lock_guard const lock(mutex_);
    registry_.emplace(&conn, std::move(*auth));  // 所有权迁入 registry_
  }
  // 无快照重放：前端初始状态由 agent 周期上报补全（cpu/memory/disk 3s、
  // containers 5s、status 15s，均 retain）
  LOG(INFO) << "Report WS opened, remote_ip=" << conn.get_remote_ip()
            << ", role=" << role;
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
  const std::string json = BuildPushJson(responder_, topic, report);
  if (json.empty()) {
    return;  // 空 oneof 上报：不推送
  }

  // 更新工位容器视图的解析输入（与推送无关，无论有无连接都维护）
  const auto site = net::mqtt::ServerReportTopicSite(topic);
  const auto server_id = net::mqtt::ServerReportTopicServerId(topic);
  if (site.has_value() && server_id.has_value()) {
    switch (report.payload_case()) {
      case ServerReport::kServerInfo: {
        ServerLive &live = server_live_[*server_id];
        live.site_id = std::string(*site);
        live.status = report.server_info().status();
        live.vips.assign(report.server_info().vips().begin(),
                         report.server_info().vips().end());
        break;
      }
      case ServerReport::kContainersReport: {
        // 帧到达时对每个容器名解析一次、按工位名建索引（O(C)），视图
        // 重算纯查表；非 necessi 容器（无工位名后缀）不进索引，视图不消费
        std::map<std::string, ContainerStateInfo> index;
        for (const auto &container : report.containers_report().containers()) {
          const auto parts = ParseNecessiContainerNameView(
              container.name(), kNecessiContainerPrefix);
          if (!parts.has_value()) {
            continue;
          }
          index.emplace(std::string(parts->workstation_name),
                        ContainerStateInfo{container.name(), container.status(),
                                           container.cpu_percent(),
                                           container.memory_used_bytes(),
                                           container.memory_limit_bytes()});
        }
        server_containers_[*server_id] = std::move(index);
        break;
      }
      default:
        break;
    }
    if (report.payload_case() == ServerReport::kServerInfo ||
        report.payload_case() == ServerReport::kContainersReport) {
      // 无在线连接跳过视图重算（视图无缓存无重放，连接出现后由
      // 下一次上报帧补全）
      if (!registry_.empty()) {
        RecomputeWorkstationViews(*site);
      }
    }
  }

  // 直接转发给在线连接（无快照缓存：registry 为空时循环即空转）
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

void ReportWsApi::RecomputeWorkstationViews(std::string_view site_id) {
  const std::string site(site_id);
  const auto now = std::chrono::steady_clock::now();

  // 工位列表（TTL 10s）：agent 写站点本地库 → agent-mongodb-sync 同步上云，
  // 新工位可能有同步延迟，缓存短周期刷新
  auto ws_time_it = workstation_cache_time_.find(site);
  if (ws_time_it == workstation_cache_time_.end() ||
      now - ws_time_it->second > kWorkstationCacheTtl) {
    ListWorkstationsHttpResponse workstations;
    if (!workstation_dao_.List(workstations, site_id)) {
      LOG(ERROR) << "Failed to list workstations for site " << site_id
                 << ", skip workstation container views";
      return;
    }
    workstation_cache_[site] = std::move(workstations);
    workstation_cache_time_[site] = now;
  }
  const ListWorkstationsHttpResponse &workstations = workstation_cache_[site];

  // 持有者解析：status==ONLINE 且 vip ∈ 运行时 vips（对齐 develop 的
  // GetByVip——只看运行时持有，不依赖 DB vip_configs，配置过期/迁移
  // 窗口期不影响容器归属）；vip 跨场地可能重复（各场地同一套 VIP 模板），
  // 先按 site_id 过滤，本场地内首个匹配即持有者
  std::map<std::string, std::string> vip_to_server;
  for (const auto &[server_id, live] : server_live_) {
    if (live.status != SERVER_STATE_ONLINE || live.site_id != site) {
      continue;
    }
    for (const auto &vip : live.vips) {
      vip_to_server.emplace(vip, server_id);
    }
  }

  ServerStatusPush push;
  push.set_topic(WorkstationViewTopic(site_id));
  auto *dst = push.mutable_workstation_container_report();
  dst->set_site_id(site);
  for (const auto &workstation : workstations.workstations()) {
    auto *view = dst->add_views();
    view->set_workstation_id(workstation.workstation_id());
    const auto holder_it = vip_to_server.find(workstation.vip());
    if (holder_it == vip_to_server.end()) {
      continue;  // 无 ONLINE 持有者：container_name 留空 → 前端渲染 "-"
    }
    const auto containers_it = server_containers_.find(holder_it->second);
    if (containers_it == server_containers_.end()) {
      continue;  // 持有者尚未上报容器（接管后首个 5s）
    }
    // 索引在帧到达时已按工位名建好，此处纯查表（O(log C)）
    const auto view_it = containers_it->second.find(workstation.name());
    if (view_it == containers_it->second.end()) {
      continue;  // 持有者上无该工位的容器：container_name 留空 → 前端 "-"
    }
    const ContainerStateInfo &container = view_it->second;
    view->set_container_name(container.name);
    view->set_container_status(container.status);
    view->set_container_cpu_percent(container.cpu_percent);
    view->set_container_memory_used_bytes(container.memory_used_bytes);
    view->set_container_memory_limit_bytes(container.memory_limit_bytes);
  }

  // 每次重算直接推送：无快照缓存也无变化检测，前端按 site 整体替换
  // （容器帧每 5s 触发重算，视图帧幂等）
  const std::string json = responder_.Json(push);
  for (const auto &[conn, auth] : registry_) {
    if (MatchesFilter(auth, push.topic())) {
      conn->send_text(json);
    }
  }
}

}  // namespace greenseer
