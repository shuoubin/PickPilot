#include "agent_service.hpp"

using grpc::CallbackServerContext;
using grpc::ServerUnaryReactor;
using grpc::Status;

namespace greenseer {

ServerUnaryReactor *AgentServiceImpl::HealthCheck(
    CallbackServerContext *context, const google::protobuf::Empty * /*request*/,
    HealthCheckReponse *response) {
  response->set_status(ServerState::SERVER_STATE_ONLINE);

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

}  // namespace greenseer