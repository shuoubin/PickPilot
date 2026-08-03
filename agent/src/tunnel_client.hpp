#pragma once

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

#include "../../common/pending_manager.hpp"
#include "../../common/worker_queue.hpp"
#include "agent.grpc.pb.h"
#include "crow.h"
#include "data_cleaner.hpp"
#include "docker_client.hpp"
#include "model_publish.hpp"
#include "mongodb_helper.hpp"
#include "vip_state.hpp"

namespace greenseer {

struct TunnelClientOptions {
  std::string backend_host;
  uint16_t backend_port;
  std::string tls_ca;
  std::string tls_client_cert;
  std::string tls_client_key;
  std::string tls_server_name;
  bool use_tls;
  int heartbeat_idle_seconds;
  int resource_report_interval_seconds;
  int container_report_interval_seconds;
  int reconnect_initial_ms;
  int reconnect_max_ms;
  std::string agent_ip;
  std::string vip_state_dir = "/run/agent-vip";
  std::string keepalived_container_name = "greenseer-keepalived";
  std::string keepalived_config_path = "/etc/keepalived/keepalived.conf";
  std::string necessi_container_prefix = "necessi_";
  std::string host_sleeping_marker_path = "/data/greenseer/host-sleeping";

  std::string necessi_data_path;
  double disk_threshold;
  int disk_check_interval;
  std::string mongodb_uri;
};

constexpr int kGrpcTimeout = 10;

struct ContainerOpResult {
  int success_count = 0;
  std::string errors;
};

class TunnelClient {
 public:
  TunnelClient(std::unique_ptr<TunnelClientOptions> options);

  void RunUntilDisconnected();

  void Disconnect();

  bool Send(const ClientMessage &msg);
  std::optional<ServerMessage> SendWaitReceive(
      const ClientMessage &request, ServerMessage::PayloadCase expected_reply,
      std::chrono::milliseconds timeout);

  ContainerOpResult RunContainerOps(
      const std::vector<std::string> &names,
      const std::function<bool(const std::string &)> &container_op,
      const char *error_prefix);

 public:
  // ==========ClientCallServer==========

  std::optional<google::protobuf::Empty> HealthCheck(
      std::chrono::milliseconds timeout = std::chrono::seconds(kGrpcTimeout));

  std::optional<google::protobuf::Empty> ReportServerResourceUsage(
      std::chrono::milliseconds timeout = std::chrono::seconds(kGrpcTimeout));

  std::optional<google::protobuf::Empty> ReportContainerState(
      bool fire_and_forget = false,
      std::chrono::milliseconds timeout = std::chrono::seconds(kGrpcTimeout));

  void QueryHealthInfo(HealthCheckRequest &msg);
  static void QueryServerResourceUsage(ServerResourceReportRequest &msg);
  bool QueryContainerState(ContainerStateReportRequest &msg);

  // ==========ServerCallClient==========

  bool Dispatch(ServerMessage &msg);

 private:
  void CreateContainer(ServerMessage &msg);
  void StartContainer(ServerMessage &msg);
  void StopContainer(ServerMessage &msg);
  void RestartContainer(ServerMessage &msg);
  void DeleteContainer(ServerMessage &msg);

  void ListImage(ServerMessage &msg);
  void CreateImage(ServerMessage &msg);

  void UpdateDiskThreshold(ServerMessage &msg);

  void CreateWorkstation(ServerMessage &msg);
  void DeleteWorkstation(ServerMessage &msg);

  void ServerSleep(ServerMessage &msg);
  void ServerWake(ServerMessage &msg);
  void DeployVipConfig(ServerMessage &msg);
  bool IsHostSleeping() const;

  //==========               ==========
 private:
  std::shared_ptr<grpc::Channel> CreateChannel() const;
  std::optional<std::string> ResolveVip();
  std::vector<std::string> ResolveVips();
  void ConnectToServer();
  void HeartbeatLoop();
  grpc::Status FinishStream();
  void StartDispatchWorker();
  void StopDispatchWorker();
  void EnqueueServerMessage(ServerMessage msg);
  void SendHeartbeat(ClientMessage::PayloadCase payload_case);
  void RequestFollowUpHealthCheck(int delay_seconds);
  void InvalidateVipStateCache();

  std::unique_ptr<TunnelClientOptions> options_{};
  std::atomic<bool> running_{true};
  std::atomic<bool> heartbeat_running_{true};
  std::atomic<int> follow_up_health_check_in_seconds_{0};
  PendingManager<ServerMessage> pending_{};
  std::unique_ptr<DataCleaner> data_cleaner_{};
  std::unique_ptr<MongodbHelper> mongodb_helper_{};

  WorkerQueue<ServerMessage> dispatch_queue_{1};
  WorkerQueue<std::function<void()>> container_executor_{4};
  std::mutex write_mutex_{};

  // ConnectToServer返回前有效
  std::unique_ptr<grpc::ClientReaderWriter<ClientMessage, ServerMessage>>
      stream_{};
  std::unique_ptr<grpc::ClientContext> context_{};
  std::chrono::steady_clock::time_point last_container_report_{};
  CachedVipState vip_state_cache_{};
  std::unordered_set<std::string> last_known_vips_{};
};

}  // namespace greenseer
