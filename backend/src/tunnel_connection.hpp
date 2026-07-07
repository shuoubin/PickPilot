#pragma once

#include <chrono>
#include <cstdint>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "../../common/pending_manager.hpp"
#include "grpcpp/grpcpp.h"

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

  bool IsAlive(std::chrono::seconds offline_threshold);
  void Shutdown();

  bool Send(const ServerMessage &msg);

  std::optional<ClientMessage> SendWaitReceive(
      const ServerMessage &request, ClientMessage::PayloadCase expected_reply,
      std::chrono::milliseconds timeout);

  void SetReply(ClientMessage &msg) { pending_.SetReply(msg); }

 public:
  // ==========ClientCallServer==========

  bool Dispatch(ClientMessage &msg, TunnelServer *server);

 private:
  void HealthCheck(ClientMessage &msg, TunnelServer *server);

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

  std::optional<SyncWorkstationContainerStatesResult>
  SyncWorkstationContainerStates(
      const SyncWorkstationContainerStatesRequest &req,
      std::chrono::milliseconds timeout = std::chrono::seconds(kGrpcTimeout));
  std::optional<CreateWorkstationResult> CreateWorkstation(
      const CreateWorkstationRequest &req,
      std::chrono::milliseconds timeout = std::chrono::seconds(kGrpcTimeout));
  std::optional<DeleteWorkstationResult> DeleteWorkstation(
      const DeleteWorkstationRequest &req,
      std::chrono::milliseconds timeout = std::chrono::seconds(kGrpcTimeout));

  //==========               ==========

  HealthCheckRequest CurrentHealthInfo() {
    const std::lock_guard lock(pending_.Mutex());
    return curr_health_info_;
  }

 private:
  PendingManager<ClientMessage> pending_{};
  HealthCheckRequest curr_health_info_{};
  Stream *stream_{};
};

}  // namespace greenseer
