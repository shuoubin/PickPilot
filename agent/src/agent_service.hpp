#pragma once
#include <grpcpp/grpcpp.h>

#include "agent.grpc.pb.h"
#include "docker_client.hpp"

namespace greenseer {

class AgentServiceImpl final : public Agent::CallbackService {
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

  grpc::ServerReadReactor<ModelPublishChunk> *PublishModel(
      grpc::CallbackServerContext *context,
      ModelPublishResult *response) override;
};

}  // namespace greenseer