#include "agent_service.hpp"

#include <arpa/inet.h>
#include <grpcpp/support/server_callback.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "absl/log/log.h"
#include "model_publish_rpc.hpp"
#include "system_usage.hpp"

using grpc::CallbackServerContext;
using grpc::ServerUnaryReactor;
using grpc::Status;

namespace greenseer {

AgentServiceImpl::AgentServiceImpl() { CpuUsageCollector::GetInstance(); }

AgentServiceImpl::AgentServiceImpl(std::shared_ptr<DataCleaner> data_cleaner)
    : data_cleaner_(std::move(data_cleaner)) {
  CpuUsageCollector::GetInstance();
}

std::string Trim(std::string value) {
  auto is_ws = [](char character) {
    return character == ' ' || character == '\t' || character == '\n' ||
           character == '\r';
  };
  while (!value.empty() && is_ws(value.back())) {
    value.pop_back();
  }
  size_t start = 0;
  while (start < value.size() && is_ws(value[start])) {
    ++start;
  }
  return value.substr(start);
}

std::optional<std::string> ReadVipFromStateFile(std::string_view path) {
  std::ifstream input(path.data(), std::ios::in);
  if (!input.is_open()) {
    return std::nullopt;
  }
  std::string vip;
  std::getline(input, vip);
  vip = Trim(vip);
  if (vip.empty()) {
    return std::nullopt;
  }
  return vip;
}

constexpr std::string_view kVipStateFilePath = "/run/agent-vip";
std::optional<std::string> ResolveCurrentVip() {
  static std::atomic<bool> has_logged_read_failure{false};
  auto vip = ReadVipFromStateFile(kVipStateFilePath);
  if (!vip.has_value()) {
    if (!has_logged_read_failure.exchange(true)) {
      LOG(WARNING) << "Failed to load VIP from state file: "
                   << kVipStateFilePath;
    }
    return std::nullopt;
  }
  has_logged_read_failure.store(false);
  return vip;
}
ServerUnaryReactor *AgentServiceImpl::HealthCheck(
    CallbackServerContext *context, const google::protobuf::Empty * /*request*/,
    HealthCheckResponse *response) {
  response->set_status(ServerState::SERVER_STATE_ONLINE);
  if (auto vip = ResolveCurrentVip(); vip.has_value()) {
    response->set_vip(*vip);
  }

  const DiskUsageCollector disk_usage_collector;
  const ByteUsageStats disk = greenseer::DiskUsageCollector::Collect();
  response->set_disk_total_bytes(disk.total_bytes);
  response->set_disk_used_bytes(disk.used_bytes);

  response->set_cpu_usage_percent(CpuUsageCollector::GetLatestUsage());

  const MemoryUsageCollector memory_usage_collector;
  const ByteUsageStats memory = greenseer::MemoryUsageCollector::Collect();
  response->set_memory_total_bytes(memory.total_bytes);
  response->set_memory_used_bytes(memory.used_bytes);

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

ServerUnaryReactor *AgentServiceImpl::ListImage(
    CallbackServerContext *context, const ListDockerImageRequest *request,
    ListDockerImageResult *result) {
  auto &docker_client = DockerClient::GetInstance();
  docker_client.ListImage(*request, *result);

  ServerUnaryReactor *reactor = context->DefaultReactor();
  reactor->Finish(Status::OK);
  return reactor;
}

grpc::ServerUnaryReactor *AgentServiceImpl::CreateImage(
    grpc::CallbackServerContext *context,
    const CreateDockerImageRequest *request, CreateDockerImageResult *result) {
  auto &docker_client = DockerClient::GetInstance();
  docker_client.CreateImage(*request, *result);

  ServerUnaryReactor *reactor = context->DefaultReactor();
  reactor->Finish(Status::OK);
  return reactor;
}

grpc::ServerReadReactor<ModelPublishChunk> *AgentServiceImpl::PublishModel(
    grpc::CallbackServerContext * /*context*/, ModelPublishResult *response) {
  return NewModelPublishReactor(response);
}

ServerUnaryReactor *AgentServiceImpl::UpdateDiskThreshold(
    CallbackServerContext *context, const UpdateDiskThresholdRequest *request,
    UpdateDiskThresholdResult *result) {
  ServerUnaryReactor *reactor = context->DefaultReactor();
  LOG(INFO) << "Disk threshold update received: server_id="
            << request->server_id()
            << ", threshold=" << request->disk_threshold_percent();

  if (!data_cleaner_) {
    result->set_code(1);
    result->set_message("Data cleaner not configured");
    result->set_effective_threshold_percent(0.0);
    reactor->Finish(Status::OK);
    return reactor;
  }

  if (!data_cleaner_->UpdateThreshold(request->disk_threshold_percent())) {
    result->set_code(2);
    result->set_message("Invalid threshold range, expected (0, 1]");
  } else {
    result->set_code(0);
    result->set_message("Disk cleanup threshold updated");
  }
  result->set_effective_threshold_percent(data_cleaner_->GetThreshold());

  reactor->Finish(Status::OK);
  return reactor;
}

}  // namespace greenseer
