#pragma once
#include <chrono>
#include <memory>
#include <mutex>
#include <optional>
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
  std::optional<double> cpu_usage_percent;
  std::optional<uint64_t> memory_total_bytes;
  std::optional<uint64_t> memory_used_bytes;
  std::string vip;
};

struct WorkstationEndpoint {
  std::string vip;
  int vport = 0;
};

// 懒加载 gRPC Channel 缓存（按 server_id）；工作站 VIP
// 通道单独缓存。无后台轮询。
class AgentNodeManager {
 public:
  AgentNodeManager();
  virtual ~AgentNodeManager() = default;

  std::shared_ptr<Agent::Stub> GetStubForServer(const std::string &server_id,
                                                const std::string &server_ip,
                                                int server_port);

  // VIP 模型过渡：按 vip + 固定 Agent 端口连接。
  std::shared_ptr<Agent::Stub> GetStubForServer(const std::string &server_id,
                                                const std::string &server_vip);

  std::shared_ptr<Agent::Stub> GetOnlineAgentStubOrNull(
      const std::string &server_id, const std::string &server_ip,
      int server_port);

  std::shared_ptr<Agent::Stub> GetOnlineAgentStubOrNull(
      const std::string &server_id, const std::string &server_vip);

  void EvictServerChannel(const std::string &server_id);

  static ServerLiveStatus FetchServerLiveState(Agent::Stub &stub);
  ServerLiveStatus FetchServerLiveStateForServer(const std::string &server_id,
                                                 Agent::Stub &stub);
  bool UpdateDiskThresholdForServer(
      const std::string &server_id, const std::string &server_ip,
      int server_port, const UpdateDiskThresholdRequest &request,
      UpdateDiskThresholdResult *result_out = nullptr);

  bool UpdateDiskThresholdForServer(
      const std::string &server_id, const std::string &server_vip,
      const UpdateDiskThresholdRequest &request,
      UpdateDiskThresholdResult *result_out = nullptr);

  void AddWorkstation(const std::string &workstation_id,
                      const WorkstationEndpoint &endpoint);
  void RemoveWorkstation(const std::string &workstation_id);
  std::shared_ptr<Agent::Stub> GetAgentNodeByWorkstationId(
      const std::string &workstation_id);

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
  std::unordered_map<std::string, ChannelEntry> workstation_id_to_channel_;
  std::unique_ptr<std::mutex> mt_ = std::make_unique<std::mutex>();
  std::unique_ptr<std::mutex> mt_workstation_ = std::make_unique<std::mutex>();

  grpc::ChannelArguments args_;

  static std::string MakeAddress(const std::string &host_ip, int port);
};

}  // namespace greenseer
