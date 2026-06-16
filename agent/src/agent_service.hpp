#pragma once
#include <grpcpp/grpcpp.h>

#include <cstdint>
#include <memory>

#include "agent.grpc.pb.h"
#include "data_cleaner.hpp"
#include "docker_client.hpp"

namespace greenseer {

class AgentServiceImpl final : public Agent::CallbackService {
 public:
  AgentServiceImpl();
  explicit AgentServiceImpl(std::shared_ptr<DataCleaner> data_cleaner);

 private:
  virtual grpc::ServerUnaryReactor *HealthCheck(
      grpc::CallbackServerContext *context,
      const google::protobuf::Empty *request,
      HealthCheckResponse *response) override;

  virtual grpc::ServerUnaryReactor *ListContainerState(
      grpc::CallbackServerContext *context,
      const google::protobuf::Empty *request,
      ListContainerStateResult *result) override;

  virtual grpc::ServerUnaryReactor *CreateContainer(
      grpc::CallbackServerContext *context,
      const CreateContainerRequest *request,
      CreateContainerResult *result) override;

  virtual grpc::ServerUnaryReactor *StartContainer(
      grpc::CallbackServerContext *context,
      const StartContainerRequest *request,
      StartContainerResult *result) override;

  virtual grpc::ServerUnaryReactor *StopContainer(
      grpc::CallbackServerContext *context, const StopContainerRequest *request,
      StopContainerResult *result) override;

  virtual grpc::ServerUnaryReactor *RestartContainer(
      grpc::CallbackServerContext *context,
      const RestartContainerRequest *request,
      RestartContainerResult *result) override;

  virtual grpc::ServerUnaryReactor *DeleteContainer(
      grpc::CallbackServerContext *context,
      const DeleteContainerRequest *request,
      DeleteContainerResult *result) override;

  virtual grpc::ServerUnaryReactor *ListImage(
      grpc::CallbackServerContext *context,
      const ListDockerImageRequest *request,
      ListDockerImageResult *result) override;

  virtual grpc::ServerUnaryReactor *CreateImage(
      grpc::CallbackServerContext *context,
      const CreateDockerImageRequest *request,
      CreateDockerImageResult *result) override;

  grpc::ServerReadReactor<ModelPublishChunk> *PublishModel(
      grpc::CallbackServerContext *context,
      ModelPublishResult *response) override;

  // 更新磁盘清理阈值（清理由 agent-node 内部定时器触发）
  virtual grpc::ServerUnaryReactor *UpdateDiskThreshold(
      grpc::CallbackServerContext *context,
      const UpdateDiskThresholdRequest *request,
      UpdateDiskThresholdResult *result) override;

  std::shared_ptr<DataCleaner> data_cleaner_;
};

}  // namespace greenseer