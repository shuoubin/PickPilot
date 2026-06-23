#include "agent_node_manager.hpp"

#include <chrono>

#include "absl/strings/str_cat.h"
#include "google/protobuf/empty.pb.h"

namespace greenseer {

namespace {

constexpr int kHealthRpcSeconds = 2;
constexpr int kThresholdRpcSeconds = 5;
constexpr int kCircuitBreakerFailureThreshold = 3;
constexpr int kCircuitBreakerOpenSeconds = 30;
constexpr int kDefaultAgentNodePort = 50051;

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
    const std::string &server_id, const std::string &server_vip) {
  return GetStubForServer(server_id, server_vip, kDefaultAgentNodePort);
}

std::shared_ptr<Agent::Stub> AgentNodeManager::GetStubForServer(
    const std::string &server_id, const std::string &server_ip,
    int server_port) {
  const std::string address = MakeAddress(server_ip, server_port);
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
    const std::string &server_id, const std::string &server_vip) {
  return GetOnlineAgentStubOrNull(server_id, server_vip, kDefaultAgentNodePort);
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
  auto ctx = DeadlineContextSeconds(kHealthRpcSeconds);
  HealthCheckResponse response;
  const auto rpc_status = stub.HealthCheck(
      ctx.get(), google::protobuf::Empty::default_instance(), &response);
  if (!rpc_status.ok()) {
    return status_out;
  }
  status_out.state = response.status();
  status_out.disk_total_bytes = response.disk_total_bytes();
  status_out.disk_used_bytes = response.disk_used_bytes();
  if (response.has_cpu_usage_percent()) {
    status_out.cpu_usage_percent = response.cpu_usage_percent();
  }
  if (response.has_memory_total_bytes()) {
    status_out.memory_total_bytes = response.memory_total_bytes();
  }
  if (response.has_memory_used_bytes()) {
    status_out.memory_used_bytes = response.memory_used_bytes();
  }
  if (response.has_vip()) {
    status_out.vip = response.vip();
  }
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

  auto ctx = DeadlineContextSeconds(kHealthRpcSeconds);
  HealthCheckResponse response;
  const auto rpc_status = stub.HealthCheck(
      ctx.get(), google::protobuf::Empty::default_instance(), &response);
  if (!rpc_status.ok()) {
    const std::lock_guard circuit_mutex_lock(*mt_);
    auto &circuit_state = server_id_to_circuit_[server_id];
    ++circuit_state.consecutive_failures;
    if (circuit_state.consecutive_failures >= kCircuitBreakerFailureThreshold) {
      circuit_state.open_until =
          now + std::chrono::seconds(kCircuitBreakerOpenSeconds);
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
  if (response.has_cpu_usage_percent()) {
    status_out.cpu_usage_percent = response.cpu_usage_percent();
  }
  if (response.has_memory_total_bytes()) {
    status_out.memory_total_bytes = response.memory_total_bytes();
  }
  if (response.has_memory_used_bytes()) {
    status_out.memory_used_bytes = response.memory_used_bytes();
  }
  if (response.has_vip()) {
    status_out.vip = response.vip();
  }
  return status_out;
}

bool AgentNodeManager::UpdateDiskThresholdForServer(
    const std::string &server_id, const std::string &server_vip,
    const UpdateDiskThresholdRequest &request,
    UpdateDiskThresholdResult *result_out) {
  return UpdateDiskThresholdForServer(
      server_id, server_vip, kDefaultAgentNodePort, request, result_out);
}

bool AgentNodeManager::UpdateDiskThresholdForServer(
    const std::string &server_id, const std::string &server_ip, int server_port,
    const UpdateDiskThresholdRequest &request,
    UpdateDiskThresholdResult *result_out) {
  auto stub = GetStubForServer(server_id, server_ip, server_port);
  if (!stub) {
    return false;
  }
  auto ctx = DeadlineContextSeconds(kThresholdRpcSeconds);
  UpdateDiskThresholdResult response;
  const auto rpc_status =
      stub->UpdateDiskThreshold(ctx.get(), request, &response);
  if (!rpc_status.ok()) {
    return false;
  }
  if (result_out != nullptr) {
    *result_out = response;
  }
  return true;
}

void AgentNodeManager::AddWorkstation(const std::string &workstation_id,
                                      const WorkstationEndpoint &endpoint) {
  const std::lock_guard lg_workstation(*mt_workstation_);
  if (endpoint.vip.empty() || endpoint.vport <= 0) {
    workstation_id_to_channel_.erase(workstation_id);
    return;
  }
  const std::string address = MakeAddress(endpoint.vip, endpoint.vport);
  auto channel_entry = workstation_id_to_channel_.find(workstation_id);
  if (channel_entry != workstation_id_to_channel_.end() &&
      channel_entry->second.address == address) {
    return;
  }
  auto channel = grpc::CreateCustomChannel(
      address, grpc::InsecureChannelCredentials(), args_);
  workstation_id_to_channel_[workstation_id] =
      ChannelEntry{address, std::move(channel)};
}

void AgentNodeManager::RemoveWorkstation(const std::string &workstation_id) {
  const std::lock_guard lg_workstation(*mt_workstation_);
  workstation_id_to_channel_.erase(workstation_id);
}

std::shared_ptr<Agent::Stub> AgentNodeManager::GetAgentNodeByWorkstationId(
    const std::string &workstation_id) {
  std::shared_ptr<grpc::Channel> channel;
  {
    const std::lock_guard lg_workstation(*mt_workstation_);
    auto channel_it = workstation_id_to_channel_.find(workstation_id);
    if (channel_it != workstation_id_to_channel_.end()) {
      channel = channel_it->second.channel;
    }
  }
  if (channel) {
    return std::make_shared<Agent::Stub>(channel);
  }
  return nullptr;
}

}  // namespace greenseer
