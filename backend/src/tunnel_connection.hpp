#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <functional>
#include <memory>
#include <shared_mutex>
#include <string>
#include <unordered_map>

#include "../../common/pending_manager.hpp"
#include "../../common/tunnel_message_util.hpp"
#include "agent.grpc.pb.h"
#include "container.grpc.pb.h"
#include "grpcpp/grpcpp.h"
#include "worker_queue.hpp"

namespace greenseer {

constexpr int kGrpcTimeout = 10;
constexpr int kGrpcPublishModelTimeoutSeconds = 600;

inline std::string ReadFileContents(const std::string &path) {
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    return {};
  }
  return std::string(std::istreambuf_iterator<char>(input),
                     std::istreambuf_iterator<char>());
}

class TunnelServer;

class TunnelConnection final
    : public std::enable_shared_from_this<TunnelConnection> {
 public:
  using Stream = grpc::ServerReaderWriter<ServerMessage, ClientMessage>;

  TunnelConnection(Stream *stream, HealthCheckRequest first_health);
  ~TunnelConnection();

  bool IsAlive(std::chrono::seconds offline_threshold);
  void Shutdown();

  bool Send(const ServerMessage &msg);
  bool ReadInbound(ClientMessage &msg);
  void TouchActivity();

  void StartInboundWorker(TunnelServer *server);
  void StopInboundWorker();
  void EnqueueInbound(ClientMessage msg, TunnelServer *server);

  std::optional<ClientMessage> SendWaitReceive(
      const ServerMessage &request, ClientMessage::PayloadCase expected_reply,
      std::chrono::milliseconds timeout);

  void SetReply(ClientMessage &msg) { pending_.SetReply(msg); }

 public:
  // ==========ClientCallServer==========

  bool Dispatch(ClientMessage &msg, TunnelServer *server);

 private:
  void HealthCheck(ClientMessage &msg, TunnelServer *server);
  void ServerResourceUsageReport(ClientMessage &msg, TunnelServer *server);
  void ContainerStateReport(ClientMessage &msg, TunnelServer *server);

 public:
  // ==========ServerCallClient==========

  std::optional<CreateContainerResult> CreateContainer(
      const CreateContainerRequest &request,
      std::chrono::milliseconds timeout = std::chrono::seconds(kGrpcTimeout));
  std::optional<StartContainerResult> StartContainer(
      const StartContainerRequest &request,
      std::chrono::milliseconds timeout = std::chrono::seconds(kGrpcTimeout));
  std::optional<StopContainerResult> StopContainer(
      const StopContainerRequest &request,
      std::chrono::milliseconds timeout = std::chrono::seconds(kGrpcTimeout));
  std::optional<RestartContainerResult> RestartContainer(
      const RestartContainerRequest &request,
      std::chrono::milliseconds timeout = std::chrono::seconds(kGrpcTimeout));
  std::optional<DeleteContainerResult> DeleteContainer(
      const DeleteContainerRequest &request,
      std::chrono::milliseconds timeout = std::chrono::seconds(kGrpcTimeout));

  std::optional<UpdateDiskThresholdResult> UpdateDiskThreshold(
      const UpdateDiskThresholdRequest &request,
      std::chrono::milliseconds timeout = std::chrono::seconds(5));

  ModelPublishResult PublishModel(
      const std::string &absolute_file_path, std::monostate,
      const std::string &basename,
      std::chrono::milliseconds timeout =
          std::chrono::seconds(kGrpcPublishModelTimeoutSeconds));

  std::optional<ListDockerImageResult> ListImage(
      const ListDockerImageRequest &req,
      std::chrono::milliseconds timeout = std::chrono::seconds(kGrpcTimeout));
  std::optional<CreateDockerImageResult> CreateImage(
      const CreateDockerImageRequest &req,
      std::chrono::milliseconds timeout = std::chrono::seconds(kGrpcTimeout));

  std::optional<CreateWorkstationResult> CreateWorkstation(
      const CreateWorkstationRequest &req,
      std::chrono::milliseconds timeout = std::chrono::seconds(kGrpcTimeout));
  std::optional<DeleteWorkstationResult> DeleteWorkstation(
      const DeleteWorkstationRequest &req,
      std::chrono::milliseconds timeout = std::chrono::seconds(kGrpcTimeout));

  std::optional<ServerSleepResult> ServerSleep(
      const ServerSleepRequest &request,
      std::chrono::milliseconds timeout = std::chrono::seconds(120));
  std::optional<ServerWakeResult> ServerWake(
      const ServerWakeRequest &request,
      std::chrono::milliseconds timeout = std::chrono::seconds(120));
  std::optional<DeployVipConfigResult> DeployVipConfig(
      const DeployVipConfigRequest &request,
      std::chrono::milliseconds timeout = std::chrono::seconds(60));

  //==========               ==========

  HealthCheckRequest CurrentHealthInfo() {
    const std::lock_guard lock(pending_.Mutex());
    return curr_health_info_;
  }
  ServerResourceReportRequest CurrentResourceUsage() {
    const std::lock_guard lock(pending_.Mutex());
    return curr_resource_info_;
  }
  ContainerState CurrentContainerState(const std::string &name);

 private:
  PendingManager<ClientMessage> pending_{};
  HealthCheckRequest curr_health_info_{};
  ServerResourceReportRequest curr_resource_info_{};
  // vip -> 容器状态
  std::unordered_map<std::string, ContainerState> curr_container_state_{};
  Stream *stream_{};
  mutable std::shared_mutex stream_lifetime_mutex_{};
  std::mutex write_mutex_{};
  WorkerQueue<ClientMessage> inbound_queue_{1};
  TunnelServer *inbound_server_{nullptr};
};

}  // namespace greenseer
