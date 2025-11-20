#pragma once
#include <atomic>
#include <memory>
#include <string>
#include <thread>
#include <unordered_map>

#include "agent.grpc.pb.h"
#include "grpcpp/grpcpp.h"

namespace greenseer {
struct GrpcChannelInfo {
  std::shared_ptr<grpc::Channel> channel;
  ServerState status;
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