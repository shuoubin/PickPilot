#include "agent_node_manager.hpp"

#include <chrono>

#include "absl/strings/str_cat.h"
#include "google/protobuf/empty.pb.h"

namespace greenseer {

namespace {

// TODO(wangjie) 并发探测已经落地，后续可结合线上数据再调整该超时。
constexpr int k_health_rpc_seconds = 2;
constexpr int k_circuit_breaker_failure_threshold = 3;
constexpr int k_circuit_breaker_open_seconds = 30;

std::unique_ptr<grpc::ClientContext> DeadlineContextSeconds(int seconds) {
  auto ctx = std::make_unique<grpc::ClientContext>();
  ctx->set_deadline(std::chrono::system_clock::now() +
                    std::chrono::seconds(seconds));
  return ctx;
}

}  // namespace

AgentNodeManager::AgentNodeManager() {
  args_.SetInt(GRPC_ARG_KEEPALIVE_TIME_MS, 20 * 1000);
  args_.SetInt(GRPC_ARG_KEEPALIVE_TIMEOUT_MS, 10 * 1000);
  args_.SetInt(GRPC_ARG_KEEPALIVE_PERMIT_WITHOUT_CALLS, 1);
}

std::string AgentNodeManager::MakeAddress(const std::string &host_ip,
                                          int port) {
  return absl::StrCat(host_ip, ":", port);
}

std::shared_ptr<Agent::Stub> AgentNodeManager::GetStubForServer(
    const std::string &server_id, const std::string &server_ip,
    int server_port) {
  const std::string address = MakeAddress(server_ip, server_port);
  // TODO(optimize): 若未来引入动态服务发现或高并发冷启动，
  // 可改为 double-check locking，在锁外创建 channel 以缩短临界区。
  const std::lock_guard channel_mutex_lock(*mt_);
  auto channel_entry = server_id_to_channel_.find(server_id);
  if (channel_entry != server_id_to_channel_.end() &&
      channel_entry->second.address == address &&
      channel_entry->second.channel) {
    return std::make_shared<Agent::Stub>(channel_entry->second.channel);
  }
  auto channel = grpc::CreateCustomChannel(
      address, grpc::InsecureChannelCredentials(), args_);
  server_id_to_channel_[server_id] = ChannelEntry{address, std::move(channel)};
  return std::make_shared<Agent::Stub>(
      server_id_to_channel_[server_id].channel);
}

std::shared_ptr<Agent::Stub> AgentNodeManager::GetOnlineAgentStubOrNull(
    const std::string &server_id, const std::string &server_ip,
    int server_port) {
  auto stub = GetStubForServer(server_id, server_ip, server_port);
  if (!stub) {
    return nullptr;
  }
  const auto live_status = FetchServerLiveStateForServer(server_id, *stub);
  if (live_status.state != ServerState::SERVER_STATE_ONLINE) {
    return nullptr;
  }
  return stub;
}

void AgentNodeManager::EvictServerChannel(const std::string &server_id) {
  const std::lock_guard eviction_mutex_lock(*mt_);
  server_id_to_channel_.erase(server_id);
  server_id_to_circuit_.erase(server_id);
}

ServerLiveStatus AgentNodeManager::FetchServerLiveState(Agent::Stub &stub) {
  ServerLiveStatus status_out;
  auto ctx = DeadlineContextSeconds(k_health_rpc_seconds);
  HealthCheckReponse response;
  const auto rpc_status = stub.HealthCheck(
      ctx.get(), google::protobuf::Empty::default_instance(), &response);
  if (!rpc_status.ok()) {
    return status_out;
  }
  status_out.state = response.status();
  status_out.disk_total_bytes = response.disk_total_bytes();
  status_out.disk_used_bytes = response.disk_used_bytes();
  return status_out;
}

ServerLiveStatus AgentNodeManager::FetchServerLiveStateForServer(
    const std::string &server_id, Agent::Stub &stub) {
  const auto now = std::chrono::steady_clock::now();
  {
    const std::lock_guard circuit_mutex_lock(*mt_);
    auto circuit_state = server_id_to_circuit_.find(server_id);
    if (circuit_state != server_id_to_circuit_.end() &&
        now < circuit_state->second.open_until) {
      return ServerLiveStatus{};
    }
  }

  auto ctx = DeadlineContextSeconds(k_health_rpc_seconds);
  HealthCheckReponse response;
  const auto rpc_status = stub.HealthCheck(
      ctx.get(), google::protobuf::Empty::default_instance(), &response);
  if (!rpc_status.ok()) {
    const std::lock_guard circuit_mutex_lock(*mt_);
    auto &circuit_state = server_id_to_circuit_[server_id];
    ++circuit_state.consecutive_failures;
    if (circuit_state.consecutive_failures >=
        k_circuit_breaker_failure_threshold) {
      circuit_state.open_until =
          now + std::chrono::seconds(k_circuit_breaker_open_seconds);
      circuit_state.consecutive_failures = 0;
    }
    return ServerLiveStatus{};
  }

  {
    const std::lock_guard circuit_mutex_lock(*mt_);
    auto &circuit_state = server_id_to_circuit_[server_id];
    circuit_state.consecutive_failures = 0;
    circuit_state.open_until = std::chrono::steady_clock::time_point::min();
  }

  ServerLiveStatus status_out;
  status_out.state = response.status();
  status_out.disk_total_bytes = response.disk_total_bytes();
  status_out.disk_used_bytes = response.disk_used_bytes();
  return status_out;
}

}  // namespace greenseer
