#include "tunnel_connection.hpp"

#include <utility>
#include <vector>

#include "absl/log/log.h"
#include "crow.h"
#include "tunnel_health_util.hpp"
#include "tunnel_server.hpp"

namespace greenseer {

TunnelConnection::TunnelConnection(Stream *stream,
                                   HealthCheckRequest first_health)
    : stream_(stream), curr_health_info_(std::move(first_health)) {}

TunnelConnection::~TunnelConnection() { StopInboundWorker(); }

bool TunnelConnection::ReadInbound(ClientMessage &msg) {
  const std::shared_lock lock(stream_lifetime_mutex_);
  if (stream_ == nullptr) {
    return false;
  }
  return stream_->Read(&msg);
}

void TunnelConnection::TouchActivity() { pending_.Touch(); }

bool TunnelConnection::Send(const ServerMessage &msg) {
  const std::shared_lock lifetime_lock(stream_lifetime_mutex_);
  if (stream_ == nullptr) {
    return false;
  }
  const std::lock_guard write_lock(write_mutex_);
  if (stream_->Write(msg)) {
    pending_.Touch();
    return true;
  }
  return false;
}

bool TunnelConnection::IsAlive(std::chrono::seconds offline_threshold) {
  if (stream_ == nullptr) {
    return false;
  }
  return pending_.IsAlive(offline_threshold);
}

void TunnelConnection::Shutdown() {
  StopInboundWorker();
  {
    const std::unique_lock lock(stream_lifetime_mutex_);
    stream_ = nullptr;
  }
  pending_.Cancel();
}

void TunnelConnection::StartInboundWorker(TunnelServer *server) {
  inbound_server_ = server;
  inbound_queue_.Start([this](ClientMessage msg) {
    if (!Dispatch(msg, inbound_server_)) {
      SetReply(msg);
    }
  });
}

void TunnelConnection::StopInboundWorker() {
  inbound_queue_.Stop();
  inbound_server_ = nullptr;
}

void TunnelConnection::EnqueueInbound(ClientMessage msg, TunnelServer *server) {
  inbound_queue_.Enqueue(std::move(msg));
  (void)server;
}

std::optional<ClientMessage> TunnelConnection::SendWaitReceive(
    const ServerMessage &request, ClientMessage::PayloadCase expected_reply,
    std::chrono::milliseconds timeout) {
  const uint64_t msg_id = request.id();
  auto future = pending_.AsyncWaitForReply(msg_id, timeout);
  auto cancel_guard = pending_.MakeCancelGuard(msg_id);
  if (!Send(request)) {
    return std::nullopt;
  }
  if (future.wait_for(timeout) != std::future_status::ready) {
    return std::nullopt;
  }
  ClientMessage reply = future.get();
  cancel_guard.Disable();
  if (reply.payload_case() != expected_reply) {
    return std::nullopt;
  }
  return reply;
}

bool TunnelConnection::Dispatch(ClientMessage &msg, TunnelServer *server) {
  switch (msg.payload_case()) {
    case ClientMessage::kHealthCheck:
      HealthCheck(msg, server);
      break;
    case ClientMessage::kResourceReport:
      ServerResourceUsageReport(msg, server);
      break;
    case ClientMessage::kContainerReport:
      ContainerStateReport(msg, server);
      break;
    default:
      return false;
  }
  pending_.Touch();
  return true;
}

void TunnelConnection::HealthCheck(ClientMessage &msg, TunnelServer *server) {
  const auto &health = msg.health_check();
  const auto &host_ip = health.ip();
  if (host_ip.empty()) {
    LOG(ERROR) << "HealthCheck received empty ip, previous ip = "
               << curr_health_info_.ip();
  } else {
    const std::lock_guard lock(pending_.Mutex());
    const auto old_vips = CollectHealthVips(curr_health_info_);
    const auto new_vips = CollectHealthVips(health);
    server->Registry()->SyncVips(old_vips, new_vips, shared_from_this());
    if (host_ip != curr_health_info_.ip()) {
      server->Registry()->UpdateIp(curr_health_info_.ip(), host_ip,
                                   shared_from_this());
    }
    curr_health_info_ = std::move(*msg.mutable_health_check());
  }
  ServerMessage reply;
  reply.set_id(msg.id());
  reply.mutable_health_check();
  Send(reply);
}

void TunnelConnection::ServerResourceUsageReport(ClientMessage &msg,
                                                 TunnelServer * /*server*/) {
  {
    const std::lock_guard lock(pending_.Mutex());
    curr_resource_info_ = std::move(*msg.mutable_resource_report());
  }
  ServerMessage reply;
  reply.set_id(msg.id());
  reply.mutable_resource_report();
  Send(reply);
}

void TunnelConnection::ContainerStateReport(ClientMessage &msg,
                                            TunnelServer * /*server*/) {
  {
    const std::lock_guard lock(pending_.Mutex());
    curr_container_state_.clear();
    for (auto &container :
         *msg.mutable_container_report()->mutable_containers()) {
      curr_container_state_.insert(std::make_pair(
          std::move(*container.mutable_name()), container.status()));
    }
  }

  ServerMessage reply;
  reply.set_id(msg.id());
  reply.mutable_container_report();
  Send(reply);
}

std::optional<CreateContainerResult> TunnelConnection::CreateContainer(
    const CreateContainerRequest &req, std::chrono::milliseconds timeout) {
  ServerMessage request;
  request.set_id(pending_.NextId());
  *request.mutable_create_container() = req;
  auto reply =
      SendWaitReceive(request, ClientMessage::kCreateContainer, timeout);
  if (!reply) {
    return std::nullopt;
  }
  return std::move(*reply->mutable_create_container());
}

std::optional<StartContainerResult> TunnelConnection::StartContainer(
    const StartContainerRequest &req, std::chrono::milliseconds timeout) {
  ServerMessage request;
  request.set_id(pending_.NextId());
  *request.mutable_start_container() = req;
  auto reply =
      SendWaitReceive(request, ClientMessage::kStartContainer, timeout);
  if (!reply) {
    return std::nullopt;
  }
  return std::move(*reply->mutable_start_container());
}

std::optional<StopContainerResult> TunnelConnection::StopContainer(
    const StopContainerRequest &req, std::chrono::milliseconds timeout) {
  ServerMessage request;
  request.set_id(pending_.NextId());
  *request.mutable_stop_container() = req;
  auto reply = SendWaitReceive(request, ClientMessage::kStopContainer, timeout);
  if (!reply) {
    return std::nullopt;
  }
  return std::move(*reply->mutable_stop_container());
}

std::optional<RestartContainerResult> TunnelConnection::RestartContainer(
    const RestartContainerRequest &req, std::chrono::milliseconds timeout) {
  ServerMessage request;
  request.set_id(pending_.NextId());
  *request.mutable_restart_container() = req;
  auto reply =
      SendWaitReceive(request, ClientMessage::kRestartContainer, timeout);
  if (!reply) {
    return std::nullopt;
  }
  return std::move(*reply->mutable_restart_container());
}

std::optional<DeleteContainerResult> TunnelConnection::DeleteContainer(
    const DeleteContainerRequest &req, std::chrono::milliseconds timeout) {
  ServerMessage request;
  request.set_id(pending_.NextId());
  *request.mutable_delete_container() = req;
  auto reply =
      SendWaitReceive(request, ClientMessage::kDeleteContainer, timeout);
  if (!reply) {
    return std::nullopt;
  }
  return std::move(*reply->mutable_delete_container());
}

std::optional<UpdateDiskThresholdResult> TunnelConnection::UpdateDiskThreshold(
    const UpdateDiskThresholdRequest &req, std::chrono::milliseconds timeout) {
  ServerMessage request;
  request.set_id(pending_.NextId());
  *request.mutable_update_disk_threshold() = req;
  auto reply =
      SendWaitReceive(request, ClientMessage::kUpdateDiskThreshold, timeout);
  if (!reply) {
    return std::nullopt;
  }
  return std::move(*reply->mutable_update_disk_threshold());
}

namespace {

ModelPublishResult MakePublishError(int code, std::string message) {
  ModelPublishResult result;
  result.set_code(code);
  result.set_message(std::move(message));
  return result;
}

}  // namespace

ModelPublishResult TunnelConnection::PublishModel(
    const std::string &absolute_file_path, std::monostate /*unused*/,
    const std::string &basename, std::chrono::milliseconds timeout) {
  const uint64_t msg_id = pending_.NextId();
  auto future = pending_.AsyncWaitForReply(msg_id, timeout);
  auto cancel_guard = pending_.MakeCancelGuard(msg_id);

  ServerMessage meta_msg;
  meta_msg.set_id(msg_id);
  meta_msg.mutable_publish_model_meta()->set_filename(basename);
  if (!Send(meta_msg)) {
    return MakePublishError(
        static_cast<int32_t>(crow::status::INTERNAL_SERVER_ERROR),
        "发送元数据失败");
  }

  std::ifstream input_stream(absolute_file_path, std::ios::binary);
  if (!input_stream) {
    return MakePublishError(
        static_cast<int32_t>(crow::status::INTERNAL_SERVER_ERROR),
        "读取临时模型文件失败");
  }

  constexpr auto kReadChunkBytes = static_cast<std::streamsize>(256 * 1024);
  std::vector<char> buf(static_cast<size_t>(kReadChunkBytes));
  while (true) {
    input_stream.read(buf.data(), kReadChunkBytes);
    const auto chunk_gcount = input_stream.gcount();
    if (chunk_gcount <= 0) {
      break;
    }
    ServerMessage chunk_msg;
    chunk_msg.set_id(msg_id);
    chunk_msg.mutable_publish_model_chunk()->set_data(
        buf.data(), static_cast<size_t>(chunk_gcount));
    if (!Send(chunk_msg)) {
      return MakePublishError(static_cast<int32_t>(crow::status::BAD_GATEWAY),
                              "发送模型分片失败");
    }
  }

  ServerMessage end_msg;
  end_msg.set_id(msg_id);
  end_msg.mutable_publish_model_end();
  if (!Send(end_msg)) {
    return MakePublishError(static_cast<int32_t>(crow::status::BAD_GATEWAY),
                            "写入模型结束标记失败");
  }

  if (future.wait_for(timeout) != std::future_status::ready) {
    return MakePublishError(static_cast<int32_t>(crow::status::BAD_GATEWAY),
                            "等待模型发布回复超时");
  }
  auto reply = future.get();
  cancel_guard.Disable();
  if (reply.payload_case() != ClientMessage::kPublishModel) {
    return MakePublishError(static_cast<int32_t>(crow::status::BAD_GATEWAY),
                            "模型发布回复类型错误");
  }
  return std::move(*reply.mutable_publish_model());
}

std::optional<ListDockerImageResult> TunnelConnection::ListImage(
    const ListDockerImageRequest &req, std::chrono::milliseconds timeout) {
  ServerMessage request;
  request.set_id(pending_.NextId());
  *request.mutable_list_image() = req;
  auto reply = SendWaitReceive(request, ClientMessage::kListImage, timeout);
  if (!reply) {
    return std::nullopt;
  }
  return std::move(*reply->mutable_list_image());
}

std::optional<CreateDockerImageResult> TunnelConnection::CreateImage(
    const CreateDockerImageRequest &req, std::chrono::milliseconds timeout) {
  ServerMessage request;
  request.set_id(pending_.NextId());
  *request.mutable_create_image() = req;
  auto reply = SendWaitReceive(request, ClientMessage::kCreateImage, timeout);
  if (!reply) {
    return std::nullopt;
  }
  return std::move(*reply->mutable_create_image());
}

std::optional<CreateWorkstationResult> TunnelConnection::CreateWorkstation(
    const CreateWorkstationRequest &req, std::chrono::milliseconds timeout) {
  ServerMessage request;
  request.set_id(pending_.NextId());
  *request.mutable_create_workstation() = req;
  auto reply =
      SendWaitReceive(request, ClientMessage::kCreateWorkstation, timeout);
  if (!reply) {
    return std::nullopt;
  }
  return std::move(*reply->mutable_create_workstation());
}

std::optional<DeleteWorkstationResult> TunnelConnection::DeleteWorkstation(
    const DeleteWorkstationRequest &req, std::chrono::milliseconds timeout) {
  ServerMessage request;
  request.set_id(pending_.NextId());
  *request.mutable_delete_workstation() = req;
  auto reply =
      SendWaitReceive(request, ClientMessage::kDeleteWorkstation, timeout);
  if (!reply) {
    return std::nullopt;
  }
  return std::move(*reply->mutable_delete_workstation());
}

std::optional<ServerSleepResult> TunnelConnection::ServerSleep(
    const ServerSleepRequest &req, std::chrono::milliseconds timeout) {
  ServerMessage request;
  request.set_id(pending_.NextId());
  *request.mutable_server_sleep() = req;
  auto reply = SendWaitReceive(request, ClientMessage::kServerSleep, timeout);
  if (!reply) {
    return std::nullopt;
  }
  return std::move(*reply->mutable_server_sleep());
}

std::optional<ServerWakeResult> TunnelConnection::ServerWake(
    const ServerWakeRequest &req, std::chrono::milliseconds timeout) {
  ServerMessage request;
  request.set_id(pending_.NextId());
  *request.mutable_server_wake() = req;
  auto reply = SendWaitReceive(request, ClientMessage::kServerWake, timeout);
  if (!reply) {
    return std::nullopt;
  }
  return std::move(*reply->mutable_server_wake());
}

std::optional<DeployVipConfigResult> TunnelConnection::DeployVipConfig(
    const DeployVipConfigRequest &req, std::chrono::milliseconds timeout) {
  ServerMessage request;
  request.set_id(pending_.NextId());
  *request.mutable_deploy_vip_config() = req;
  auto reply =
      SendWaitReceive(request, ClientMessage::kDeployVipConfig, timeout);
  if (!reply) {
    return std::nullopt;
  }
  return std::move(*reply->mutable_deploy_vip_config());
}

ContainerState TunnelConnection::CurrentContainerState(
    const std::string &name) {
  const std::lock_guard lock(pending_.Mutex());
  const auto iter = curr_container_state_.find(name);
  if (iter == curr_container_state_.end()) {
    return ContainerState::CONTAINER_STATE_UNSPECIFIED;
  }
  return iter->second;
}

}  // namespace greenseer
