#pragma once
#include <chrono>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

#include "agent.grpc.pb.h"
#include "grpcpp/grpcpp.h"
#include "server.pb.h"

namespace greenseer {

struct ServerLiveStatus {
  ServerState state = ServerState::SERVER_STATE_OFFLINE;
  uint64_t disk_total_bytes = 0;
  uint64_t disk_used_bytes = 0;
};

// 懒加载 gRPC Channel 缓存（按
// server_id）；地址变更时自动重建。无后台轮询、无业务真相缓存。
class AgentNodeManager {
 public:
  AgentNodeManager();
  virtual ~AgentNodeManager() = default;

  std::shared_ptr<Agent::Stub> GetStubForServer(const std::string &server_id,
                                                const std::string &server_ip,
                                                int server_port);

  // 已连接且 HealthCheck 为 ONLINE 时返回 stub，否则 nullptr
  std::shared_ptr<Agent::Stub> GetOnlineAgentStubOrNull(
      const std::string &server_id, const std::string &server_ip,
      int server_port);

  void EvictServerChannel(const std::string &server_id);

  // 对 stub 执行 HealthCheck，失败时返回 OFFLINE + 0 磁盘用量。
  static ServerLiveStatus FetchServerLiveState(Agent::Stub &stub);
  ServerLiveStatus FetchServerLiveStateForServer(const std::string &server_id,
                                                 Agent::Stub &stub);

 private:
  struct ChannelEntry {
    std::string address;
    std::shared_ptr<grpc::Channel> channel;
  };
  struct CircuitState {
    int consecutive_failures = 0;
    std::chrono::steady_clock::time_point open_until =
        std::chrono::steady_clock::time_point::min();
  };

  std::unordered_map<std::string, ChannelEntry> server_id_to_channel_;
  std::unordered_map<std::string, CircuitState> server_id_to_circuit_;
  std::unique_ptr<std::mutex> mt_ = std::make_unique<std::mutex>();

  grpc::ChannelArguments args_;

  static std::string MakeAddress(const std::string &host_ip, int port);
};

}  // namespace greenseer
