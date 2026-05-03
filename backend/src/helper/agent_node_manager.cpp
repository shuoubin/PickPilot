#include "agent_node_manager.hpp"

#include "absl/log/log.h"
#include "agent.pb.h"

namespace greenseer {
/**
 * @brief 构造函数
 * 设置GRPC通道参数，保持连接时间20秒，超时时间10秒，允许无连接调用
 */
AgentNodeManager::AgentNodeManager() {
  args_.SetInt(GRPC_ARG_KEEPALIVE_TIME_MS, 20 * 1000);     // 20 sec
  args_.SetInt(GRPC_ARG_KEEPALIVE_TIMEOUT_MS, 10 * 1000);  // 10 sec
  args_.SetInt(GRPC_ARG_KEEPALIVE_PERMIT_WITHOUT_CALLS, 1);
}
AgentNodeManager::~AgentNodeManager() { Stop(); }

/**
 * @brief 添加代理节点
 * 创建GRPC通道，添加代理节点到代理节点ID到代理节点信息的映射中
 */
void AgentNodeManager::AddAgentNode(const std::string &server_id,
                                    const std::string &server_ip,
                                    int server_port) {
  const std::lock_guard lg_server(*mt_server_);

  const std::string address = absl::StrCat(server_ip, ":", server_port);
  auto channel = grpc::CreateCustomChannel(
      address, grpc::InsecureChannelCredentials(), args_);

  grpc::ClientContext context;
  HealthCheckReponse response;
  auto status = Agent::Stub(channel).HealthCheck(
      &context, google::protobuf::Empty::default_instance(), &response);
  server_id_to_agent_node_[server_id] = std::make_shared<GrpcChannelInfo>(
      channel,
      status.ok() ? response.status() : ServerState::SERVER_STATE_OFFLINE);
}

/**
 * @brief 获取代理节点状态
 * 获取代理节点状态，如果代理节点不存在，则返回离线状态
 */
ServerState AgentNodeManager::GetAgentNodeStatus(const std::string &server_id) {
  const std::lock_guard lg_server(*mt_server_);
  auto it_server = server_id_to_agent_node_.find(server_id);
  if (it_server == server_id_to_agent_node_.end()) {
    return ServerState::SERVER_STATE_OFFLINE;
  }
  return it_server->second->status;
}

ServerDiskInfo AgentNodeManager::GetServerDiskInfo(
    const std::string &server_id) {
  ServerDiskInfo info;
  const std::lock_guard lg_server(*mt_server_);
  auto it_server = server_id_to_agent_node_.find(server_id);
  if (it_server != server_id_to_agent_node_.end()) {
    info.total_bytes = it_server->second->disk_total_bytes;
    info.used_bytes = it_server->second->disk_used_bytes;
    info.threshold_percent = it_server->second->disk_threshold_percent;

    if (info.total_bytes > 0) {
      info.usage_percent = static_cast<double>(info.used_bytes) /
                           static_cast<double>(info.total_bytes);
    } else {
      info.usage_percent = 0.0;
    }
  } else {
    // 默认值，显式设置以防万一
    info.total_bytes = 0;
    info.used_bytes = 0;
    info.usage_percent = 0.0;
    info.threshold_percent = 0.8;
  }
  return info;
}

void AgentNodeManager::SetServerThreshold(const std::string &server_id,
                                          double threshold_percent) {
  const std::lock_guard lg_server(*mt_server_);
  auto it_server = server_id_to_agent_node_.find(server_id);
  if (it_server != server_id_to_agent_node_.end()) {
    it_server->second->disk_threshold_percent = threshold_percent;
  }
}

/**
 * @brief 获取容器状态
 * 获取容器状态，如果容器不存在，则返回未指定状态
 */
ContainerState AgentNodeManager::GetContainerStatus(
    const std::string &container_id) {
  const std::lock_guard lg_container(*mt_container_);
  auto it_container_status =
      container_id_to_container_status_.find(container_id);
  if (it_container_status == container_id_to_container_status_.end()) {
    return ContainerState::CONTAINER_STATE_UNSPECIFIED;
  }
  return it_container_status->second;
}

void AgentNodeManager::RemoveContainerStatus(const std::string &container_id) {
  const std::lock_guard lg_container(*mt_container_);
  container_id_to_container_status_.erase(container_id);
}

/**
 * @brief 添加工作站
 * 添加工作站到工作站ID到代理节点ID的映射中
 */
void AgentNodeManager::AddWorkstation(const std::string &workstation_id,
                                      const std::string &server_id) {
  const std::lock_guard lg_workstation(*mt_workstation_);
  workstation_id_to_server_id_[workstation_id] = server_id;
}

void AgentNodeManager::RemoveWorkstation(const std::string &workstation_id) {
  const std::lock_guard lg_workstation(*mt_workstation_);
  workstation_id_to_server_id_.erase(workstation_id);
}

/**
 * @brief 获取代理节点 by 工作站ID
 * 先获取工作站ID对应的代理节点ID，再获取代理节点ID对应的代理节点
 * 如果工作站不存在或代理节点不存在，则返回空指针
 */
std::shared_ptr<Agent::Stub> AgentNodeManager::GetAgentNodeByWorkstationId(
    const std::string &workstation_id) {
  std::string server_id;
  {
    const std::lock_guard lg_workstation(*mt_workstation_);
    auto it_server_id = workstation_id_to_server_id_.find(workstation_id);
    if (it_server_id == workstation_id_to_server_id_.end()) {
      return nullptr;
    }
    server_id = it_server_id->second;
  }
  return GetAgentNodeByServerId(server_id);
}

std::shared_ptr<Agent::Stub> AgentNodeManager::GetAgentNodeByServerId(
    const std::string &server_id) {
  const std::lock_guard lg_server(*mt_server_);
  auto it_agent_node = server_id_to_agent_node_.find(server_id);
  if (it_agent_node == server_id_to_agent_node_.end()) {
    return nullptr;
  }
  return std::make_shared<Agent::Stub>(it_agent_node->second->channel);
}

std::shared_ptr<Agent::Stub> AgentNodeManager::GetOnlineAgentStubOrNull(
    const std::string &server_id) {
  const std::lock_guard lg_server(*mt_server_);
  auto it_agent_node = server_id_to_agent_node_.find(server_id);
  if (it_agent_node == server_id_to_agent_node_.end()) {
    return nullptr;
  }
  if (it_agent_node->second->status != ServerState::SERVER_STATE_ONLINE) {
    return nullptr;
  }
  return std::make_shared<Agent::Stub>(it_agent_node->second->channel);
}

std::vector<std::string> AgentNodeManager::ListRegisteredServerIds() {
  const std::lock_guard lg_server(*mt_server_);
  std::vector<std::string> out;
  out.reserve(server_id_to_agent_node_.size());
  for (const auto &entry : server_id_to_agent_node_) {
    out.push_back(entry.first);
  }
  return out;
}

void AgentNodeManager::RemoveAgentNode(const std::string &server_id) {
  const std::lock_guard lg_server(*mt_server_);
  server_id_to_agent_node_.erase(server_id);
}

/**
 * @brief 刷新代理节点和容器状态
 * 遍历代理节点，获取代理节点状态，如果代理节点状态为在线，则获取容器状态，
 * 将容器状态保存到容器ID到容器状态的映射中
 */
void AgentNodeManager::RefreshStatus() {
  // 获取代理节点信息备份，并解锁
  std::unique_lock<std::mutex> lg_server(*mt_server_);
  auto tmp_map = server_id_to_agent_node_;
  lg_server.unlock();

  for (auto &[server_id, agent_node_info] : tmp_map) {
    Agent::Stub agent_node(agent_node_info->channel);

    // 创建新的上下文用于健康检查
    grpc::ClientContext health_check_context;
    HealthCheckReponse response;
    auto status = agent_node.HealthCheck(
        &health_check_context, google::protobuf::Empty::default_instance(),
        &response);
    agent_node_info->status =
        status.ok() ? response.status() : ServerState::SERVER_STATE_OFFLINE;

    if (status.ok()) {
      agent_node_info->disk_total_bytes = response.disk_total_bytes();
      agent_node_info->disk_used_bytes = response.disk_used_bytes();
    }

    if (agent_node_info->status != ServerState::SERVER_STATE_ONLINE) {
      LOG(INFO) << "代理节点离线: " << server_id;
      continue;
    }

    // 创建新的上下文用于获取容器状态
    grpc::ClientContext list_container_context;
    ListContainerStateResult result;
    status = agent_node.ListContainerState(
        &list_container_context, google::protobuf::Empty::default_instance(),
        &result);
    if (!status.ok()) {
      LOG(ERROR) << "获取容器状态失败: " << status.error_message()
                 << " server_id: " << server_id;
      continue;
    }

    // 更新容器状态
    const std::lock_guard lg_container(*mt_container_);
    for (const auto &container_info : result.response().containers()) {
      container_id_to_container_status_[container_info.id()] =
          container_info.status();
    }
  }
}

/**
 * @brief 轮询代理节点状态线程
 * 轮询代理节点状态，每隔5秒刷新一次
 */
void AgentNodeManager::StatusCheckLoop() {
  while (running_.load()) {
    RefreshStatus();
    std::this_thread::sleep_for(std::chrono::seconds(5));
  }
}

void AgentNodeManager::Start() {
  if (running_.exchange(true)) {
    return;
  }

  th_poll_server_status =
      std::make_unique<std::thread>([this]() { StatusCheckLoop(); });
}

void AgentNodeManager::Stop() {
  if (!running_.exchange(false)) {
    return;
  }

  th_poll_server_status->join();
}

}  // namespace greenseer