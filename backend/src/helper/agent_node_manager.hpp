#pragma once
#include <atomic>
#include <memory>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "agent.grpc.pb.h"
#include "grpcpp/grpcpp.h"

namespace greenseer {

struct ServerDiskInfo {
  uint64_t total_bytes = 0;
  uint64_t used_bytes = 0;
  double usage_percent = 0.0;
  double threshold_percent = 0.0;
};

struct GrpcChannelInfo {
  std::shared_ptr<grpc::Channel> channel;
  ServerState status;
  uint64_t disk_total_bytes = 0;
  uint64_t disk_used_bytes = 0;
  double disk_threshold_percent = 0.8;

  template <typename T>
  GrpcChannelInfo(T &&channel, ServerState status)
      : channel(std::forward<T>(channel)), status(status){};
};

class AgentNodeManager {
 public:
  AgentNodeManager();
  virtual ~AgentNodeManager();

  // 添加代理节点
  void AddAgentNode(const std::string &server_id, const std::string &server_ip,
                    int server_port);
  // 获取代理节点状态
  ServerState GetAgentNodeStatus(const std::string &server_id);
  // 获取磁盘信息和阈值
  ServerDiskInfo GetServerDiskInfo(const std::string &server_id);
  // 设置报警阈值
  void SetServerThreshold(const std::string &server_id,
                          double threshold_percent);

  // 删除代理节点
  void RemoveAgentNode(const std::string &server_id);

  // 获取容器状态
  ContainerState GetContainerStatus(const std::string &container_id);
  // 删除容器
  void RemoveContainerStatus(const std::string &container_id);

  // 添加工作站
  void AddWorkstation(const std::string &workstation_id,
                      const std::string &server_id);
  // 删除工作站
  void RemoveWorkstation(const std::string &workstation_id);

  // 获取代理节点 by 工作站ID
  std::shared_ptr<Agent::Stub> GetAgentNodeByWorkstationId(
      const std::string &workstation_id);

  // 获取代理节点 by 服务器（代理节点）ID
  std::shared_ptr<Agent::Stub> GetAgentNodeByServerId(
      const std::string &server_id);

  // 单次加锁：已注册且当前状态为 ONLINE 时返回 Stub，否则 nullptr
  std::shared_ptr<Agent::Stub> GetOnlineAgentStubOrNull(
      const std::string &server_id);

  // 列出已在控制中心注册的 Agent 对应的服务器 ID（拷贝快照，线程安全）
  std::vector<std::string> ListRegisteredServerIds();

  // 刷新状态
  void RefreshStatus();

  // 启动
  void Start();
  // 停止
  void Stop();

 private:
  // 代理节点ID -> 代理节点信息
  std::unordered_map<std::string, std::shared_ptr<GrpcChannelInfo>>
      server_id_to_agent_node_;
  std::unique_ptr<std::mutex> mt_server_ = std::make_unique<std::mutex>();

  // 工作站ID -> 代理节点ID
  std::unordered_map<std::string, std::string> workstation_id_to_server_id_;
  std::unique_ptr<std::mutex> mt_workstation_ = std::make_unique<std::mutex>();

  // 容器ID -> 容器状态
  std::unordered_map<std::string, ContainerState>
      container_id_to_container_status_;
  std::unique_ptr<std::mutex> mt_container_ = std::make_unique<std::mutex>();

  // 轮询代理节点状态线
  std::unique_ptr<std::thread> th_poll_server_status;
  std::atomic_bool running_{false};

  // Agent GRPC 通道参数
  grpc::ChannelArguments args_;

  void StatusCheckLoop();
};

}  // namespace greenseer