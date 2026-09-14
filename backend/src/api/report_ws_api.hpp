#pragma once

#include <crow/app.h>
#include <crow/websocket.h>

#include <chrono>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "auth/auth_context.hpp"
#include "db/workstation_dao.hpp"
#include "http/proto_json.hpp"
#include "server_status_mqtt.pb.h"
#include "workstation_http.pb.h"

namespace greenseer {

// /api/ws/reports WebSocket 路由：MQTT 报告实时转发 + 角色/场地过滤。
// 额外承担「工位容器视图」解析：按工位 VIP 归属到当前 ONLINE 持有者
// （只看运行时 vips，对齐 develop 的 GetByVip 语义），推送给前端直接
// 消费（后端解析、前端纯展示）。
// 数据流：MqttClient 报告钩子（paho 回调线程）→ Broadcast()
//   → 按过滤条件 dispatch（asio io 线程）→ 浏览器。
// 无快照缓存、无重放：agent 上报帧直接转发，前端连接后的初始状态由
// agent 周期上报补全（cpu/memory/disk 3s、containers 5s、status 15s，
// 均 retain；后端 MQTT 重连后 broker 也会立即补发 retained 最新帧）。
// 认证：onaccept 用 cookie JWT（ParseAuthCookie）；AuthContext 经 userdata
//   从 accept 传递到 onopen，onopen 中迁入 registry_（值语义持有），
//   此后 registry_ 负责其生命周期（onclose 时随条目析构）。
class ReportWsApi {
 public:
  ReportWsApi(crow::SimpleApp &app, ProtoJsonResponder &responder,
              WorkstationDao &workstation_dao);

  void Register();

  // MQTT 报告到达时由 paho 回调线程调用；线程安全（内部加锁 + dispatch）。
  void Broadcast(const std::string &topic, const ServerReport &report);

 private:
  void OnOpen(crow::websocket::connection &conn);
  void OnClose(crow::websocket::connection &conn, const std::string &reason,
               uint16_t code);
  // 重算 site 的工位容器视图并推送（调用方需持 mutex_）；
  // 工位/服务器配置读取带 TTL 缓存，避免每个上报帧都打 DB。
  void RecomputeWorkstationViews(std::string_view site_id);

  // server_id → 最新 site_id/status/vips（kServerInfo 帧解析）
  struct ServerLive {
    std::string site_id;
    int status = SERVER_STATE_UNSPECIFIED;
    std::vector<std::string> vips;
  };

  crow::SimpleApp &app_;
  ProtoJsonResponder &responder_;
  WorkstationDao &workstation_dao_;

  // 一把锁同时保护 registry_ 与解析状态：
  // Broadcast 持锁遍历 registry_ 并 dispatch，onclose 持锁 erase——
  // 连接销毁（remove_websocket）恒发生在 onclose 返回之后，故持锁期间
  // registry_ 中的连接对象必然存活（详见 report_ws_api.cpp 注释）。
  std::mutex mutex_;
  std::unordered_map<crow::websocket::connection *, AuthContext> registry_;

  // ---- 工位容器视图解析状态 ----
  std::map<std::string, ServerLive> server_live_;
  // server_id → 工位名 → 最近一次 containers 上报中该工位的 necessi 容器
  // （含资源用量；非运行态/采集失败为 0）。帧到达时按名解析一次建索引，
  // 视图重算纯查表（避免每工位×每容器重复解析）；非 necessi 容器不进
  // 索引（视图不消费）。
  struct ContainerStateInfo {
    std::string name;
    int32_t status = 0;
    double cpu_percent = 0.0;
    uint64_t memory_used_bytes = 0;
    uint64_t memory_limit_bytes = 0;
  };
  std::map<std::string, std::map<std::string, ContainerStateInfo>>
      server_containers_;
  // DB 读取 TTL 缓存（paho 回调线程同步查询，靠 TTL 摊薄）
  std::map<std::string, ListWorkstationsHttpResponse> workstation_cache_;
  std::map<std::string, std::chrono::steady_clock::time_point>
      workstation_cache_time_;
};

}  // namespace greenseer
