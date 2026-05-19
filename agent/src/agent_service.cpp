#include "agent_service.hpp"

#include <grpcpp/support/server_callback.h>
#include <sys/statvfs.h>

#include "model_publish_rpc.hpp"

using grpc::CallbackServerContext;
using grpc::ServerUnaryReactor;
using grpc::Status;

namespace greenseer {

ServerUnaryReactor *AgentServiceImpl::HealthCheck(
    CallbackServerContext *context, const google::protobuf::Empty * /*request*/,
    HealthCheckResponse *response) {
  response->set_status(ServerState::SERVER_STATE_ONLINE);

  struct statvfs stat {};
  if (statvfs("/", &stat) == 0) {
    uint64_t const total = stat.f_blocks * stat.f_frsize;
    uint64_t const available = stat.f_bavail * stat.f_frsize;
    uint64_t const used = total - available;

    response->set_disk_total_bytes(total);
    response->set_disk_used_bytes(used);
  }

  ServerUnaryReactor *reactor = context->DefaultReactor();
  reactor->Finish(Status::OK);
  return reactor;
}

ServerUnaryReactor *AgentServiceImpl::ListContainerState(
    CallbackServerContext *context, const google::protobuf::Empty * /*request*/,
    ListContainerStateResult *result) {
  auto &docker_client = DockerClient::GetInstance();
  docker_client.ListContainerState(*result);

  ServerUnaryReactor *reactor = context->DefaultReactor();
  reactor->Finish(Status::OK);
  return reactor;
}

ServerUnaryReactor *AgentServiceImpl::CreateContainer(
    CallbackServerContext *context, const CreateContainerRequest *request,
    CreateContainerResult *result) {
  auto &docker_client = DockerClient::GetInstance();
  docker_client.CreateContainer(*request, *result);

  ServerUnaryReactor *reactor = context->DefaultReactor();
  reactor->Finish(Status::OK);
  return reactor;
}

ServerUnaryReactor *AgentServiceImpl::StartContainer(
    CallbackServerContext *context, const StartContainerRequest *request,
    StartContainerResult *result) {
  auto &docker_client = DockerClient::GetInstance();
  docker_client.StartContainer(*request, *result);

  ServerUnaryReactor *reactor = context->DefaultReactor();
  reactor->Finish(Status::OK);
  return reactor;
}

ServerUnaryReactor *AgentServiceImpl::StopContainer(
    CallbackServerContext *context, const StopContainerRequest *request,
    StopContainerResult *result) {
  auto &docker_client = DockerClient::GetInstance();
  docker_client.StopContainer(*request, *result);

  ServerUnaryReactor *reactor = context->DefaultReactor();
  reactor->Finish(Status::OK);
  return reactor;
}

ServerUnaryReactor *AgentServiceImpl::RestartContainer(
    CallbackServerContext *context, const RestartContainerRequest *request,
    RestartContainerResult *result) {
  auto &docker_client = DockerClient::GetInstance();
  docker_client.RestartContainer(*request, *result);

  ServerUnaryReactor *reactor = context->DefaultReactor();
  reactor->Finish(Status::OK);
  return reactor;
}

ServerUnaryReactor *AgentServiceImpl::DeleteContainer(
    CallbackServerContext *context, const DeleteContainerRequest *request,
    DeleteContainerResult *result) {
  auto &docker_client = DockerClient::GetInstance();
  docker_client.DeleteContainer(*request, *result);

  ServerUnaryReactor *reactor = context->DefaultReactor();
  reactor->Finish(Status::OK);
  return reactor;
}

grpc::ServerReadReactor<ModelPublishChunk> *AgentServiceImpl::PublishModel(
    grpc::CallbackServerContext * /*context*/, ModelPublishResult *response) {
  return NewModelPublishReactor(response);
}

}  // namespace greenseer
