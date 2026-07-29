#include "tunnel_client.hpp"

#include <grpcpp/grpcpp.h>

#include <fstream>

#include "absl/flags/flag.h"
#include "absl/log/log.h"
#include "absl/strings/str_format.h"
#include "system_usage.hpp"

namespace greenseer {

namespace {

std::string ReadFileContents(const std::string &path) {
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    return {};
  }
  return std::string(std::istreambuf_iterator<char>(input),
                     std::istreambuf_iterator<char>());
}

std::optional<std::string> ReadVipFromStateFile(const std::string &path) {
  std::ifstream input(path, std::ios::in);
  if (!input.is_open()) {
    return std::nullopt;
  }
  std::string vip;
  std::getline(input, vip);
  while (!vip.empty() && (vip.back() == ' ' || vip.back() == '\t' ||
                          vip.back() == '\n' || vip.back() == '\r')) {
    vip.pop_back();
  }
  size_t start = 0;
  while (start < vip.size() && (vip[start] == ' ' || vip[start] == '\t' ||
                                vip[start] == '\n' || vip[start] == '\r')) {
    ++start;
  }
  vip = vip.substr(start);
  if (vip.empty()) {
    return std::nullopt;
  }
  return vip;
}

}  // namespace

TunnelClient::TunnelClient(std::unique_ptr<TunnelClientOptions> options)
    : options_(std::move(options)) {
  data_cleaner_ = std::make_unique<DataCleaner>(
      options_->necessi_data_path, options_->disk_threshold,
      std::chrono::seconds(options_->disk_check_interval));
  data_cleaner_->StartMonitoring();

  if (!options_->mongodb_uri.empty()) {
    mongodb_helper_ = std::make_unique<MongodbHelper>(options_->mongodb_uri);
  }

  CpuUsageCollector::GetInstance();
}

std::shared_ptr<grpc::Channel> TunnelClient::CreateChannel() const {
  const std::string target =
      absl::StrFormat("%s:%d", options_->backend_host, options_->backend_port);
  grpc::ChannelArguments args;
  args.SetInt(GRPC_ARG_KEEPALIVE_TIME_MS, 20 * 1000);
  args.SetInt(GRPC_ARG_KEEPALIVE_TIMEOUT_MS, 10 * 1000);
  args.SetInt(GRPC_ARG_KEEPALIVE_PERMIT_WITHOUT_CALLS, 1);
  if (!options_->tls_server_name.empty()) {
    args.SetSslTargetNameOverride(options_->tls_server_name);
    LOG(INFO) << "TLS server name override: " << options_->tls_server_name;
  }

  if (!options_->use_tls) {
    return grpc::CreateCustomChannel(target, grpc::InsecureChannelCredentials(),
                                     args);
  }

  grpc::SslCredentialsOptions ssl_opts;
  ssl_opts.pem_root_certs = ReadFileContents(options_->tls_ca);
  ssl_opts.pem_private_key = ReadFileContents(options_->tls_client_key);
  ssl_opts.pem_cert_chain = ReadFileContents(options_->tls_client_cert);
  return grpc::CreateCustomChannel(target, grpc::SslCredentials(ssl_opts),
                                   args);
}

std::optional<std::string> TunnelClient::ResolveVip() {
  if (options_->debug_vip.empty()) {
    return ReadVipFromStateFile("/run/agent-vip");
  }
  return options_->debug_vip;
}

void TunnelClient::HeartbeatLoop() {
  const auto idle_interval =
      std::chrono::seconds(options_->heartbeat_idle_seconds);
  const auto res_interval =
      std::chrono::seconds(options_->resource_report_interval_seconds);
  const auto container_interval =
      std::chrono::seconds(options_->container_report_interval_seconds);

  std::chrono::steady_clock::time_point last_health_check =
      std::chrono::steady_clock::now();
  std::chrono::steady_clock::time_point last_res_report{};
  std::chrono::steady_clock::time_point last_container_report{};
  while (heartbeat_running_.load()) {
    std::this_thread::sleep_for(std::chrono::seconds(1));
    if (!heartbeat_running_.load()) {
      break;
    }

    auto now = std::chrono::steady_clock::now();
    if (now - last_health_check >= idle_interval) {
      last_health_check = now;
      const auto reply = HealthCheck();
      if (!reply) {
        LOG(ERROR) << "HealthCheck no reply";
      }
    }

    {
      const std::lock_guard lock(pending_.Mutex());
      last_container_report = last_container_report_;
    }
    now = std::chrono::steady_clock::now();
    if (now - last_container_report >= container_interval) {
      const auto reply = ReportContainerState();
      if (!reply) {
        LOG(ERROR) << "ReportContainerState no reply";
      }
    }

    now = std::chrono::steady_clock::now();
    if (now - last_res_report >= res_interval) {
      last_res_report = now;
      const auto reply = ReportServerResourceUsage();
      if (!reply) {
        LOG(ERROR) << "ReportServerResourceUsage no reply";
      }
    }
  }
}

bool TunnelClient::Send(const ClientMessage &msg) {
  const std::lock_guard lock(pending_.Mutex());
  if (stream_ && stream_->Write(msg)) {
    pending_.Touch();
    return true;
  }
  return false;
}

std::optional<ServerMessage> TunnelClient::SendWaitReceive(
    const ClientMessage &request, ServerMessage::PayloadCase expected_reply,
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
  ServerMessage reply = future.get();
  if (reply.payload_case() != expected_reply) {
    return std::nullopt;
  }
  return reply;
}

grpc::Status TunnelClient::FinishStream() {
  const std::lock_guard lock(pending_.Mutex());
  if (!stream_) {
    return grpc::Status::OK;
  }
  context_->TryCancel();
  stream_->WritesDone();
  auto ret = stream_->Finish();
  stream_.reset();
  context_.reset();
  return ret;
}

void TunnelClient::ConnectToServer() {
  const auto channel = CreateChannel();
  if (!channel) {
    LOG(ERROR) << "Failed to create gRPC channel";
    return;
  }
  const auto stub = TunnelService::NewStub(channel);
  {
    const std::lock_guard lock(pending_.Mutex());
    context_ = std::make_unique<grpc::ClientContext>();
    stream_ = stub->Connect(context_.get());
  }

  ClientMessage reg_msg;
  reg_msg.set_id(0);
  QueryHealthInfo(*reg_msg.mutable_register_()->mutable_health_check());
  if (reg_msg.register_().health_check().vip().empty()) {
    LOG(ERROR) << "Failed to read vip";
    FinishStream();
    return;
  }
  if (reg_msg.register_().health_check().ip().empty()) {
    LOG(ERROR) << "Agent IP is required (--agent_ip)";
    FinishStream();
    return;
  }
  if (!Send(reg_msg)) {
    LOG(ERROR) << "Failed to send Register message";
    FinishStream();
    return;
  }
  LOG(INFO) << "Tunnel connected, registered ip="
            << reg_msg.register_().health_check().ip()
            << " vip=" << reg_msg.register_().health_check().vip();

  heartbeat_running_.store(true);
  std::thread heartbeat_thread([this] { HeartbeatLoop(); });

  ServerMessage msg;
  while (running_.load() && stream_->Read(&msg)) {
    if (!Dispatch(msg)) {
      pending_.SetReply(msg);
    }
  }

  heartbeat_running_.store(false);
  if (heartbeat_thread.joinable()) {
    heartbeat_thread.join();
  }
  const grpc::Status status = FinishStream();
  if (!status.ok()) {
    LOG(WARNING) << "Tunnel stream ended: " << status.error_code() << " "
                 << status.error_message();
  }
}

void TunnelClient::RunUntilDisconnected() {
  int backoff_ms = options_->reconnect_initial_ms;
  while (running_.load()) {
    ConnectToServer();
    if (!running_.load()) {
      break;
    }
    LOG(INFO) << "Reconnecting in " << backoff_ms << " ms";
    std::this_thread::sleep_for(std::chrono::milliseconds(backoff_ms));
    backoff_ms = std::min(backoff_ms * 2, options_->reconnect_max_ms);
  }
}

void TunnelClient::Disconnect() {
  running_.store(false);
  const std::lock_guard lock(pending_.Mutex());
  if (context_) {
    context_->TryCancel();
  }
}

std::optional<google::protobuf::Empty> TunnelClient::HealthCheck(
    std::chrono::milliseconds timeout) {
  ClientMessage request;
  request.set_id(pending_.NextId());
  QueryHealthInfo(*request.mutable_health_check());
  auto reply = SendWaitReceive(request, ServerMessage::kHealthCheck, timeout);
  if (!reply) {
    return std::nullopt;
  }
  return reply->health_check();
}

std::optional<google::protobuf::Empty> TunnelClient::ReportServerResourceUsage(
    std::chrono::milliseconds timeout) {
  ClientMessage request;
  request.set_id(pending_.NextId());
  QueryServerResourceUsage(*request.mutable_resource_report());
  auto reply =
      SendWaitReceive(request, ServerMessage::kResourceReport, timeout);
  if (!reply) {
    return std::nullopt;
  }
  return reply->resource_report();
}

void TunnelClient::QueryServerResourceUsage(ServerResourceReportRequest &msg) {
  const DiskUsageCollector disk_usage_collector;
  const ByteUsageStats disk = greenseer::DiskUsageCollector::Collect();
  msg.set_disk_total_bytes(disk.total_bytes);
  msg.set_disk_used_bytes(disk.used_bytes);

  msg.set_cpu_usage_percent(CpuUsageCollector::GetLatestUsage());

  const MemoryUsageCollector memory_usage_collector;
  const ByteUsageStats memory = greenseer::MemoryUsageCollector::Collect();
  msg.set_memory_total_bytes(memory.total_bytes);
  msg.set_memory_used_bytes(memory.used_bytes);
}

void TunnelClient::QueryHealthInfo(HealthCheckRequest &msg) {
  msg.set_status(ServerState::SERVER_STATE_ONLINE);
  const std::optional<std::string> vip = ResolveVip();
  if (vip.has_value()) {
    msg.set_vip(vip.value());
  }
  if (!options_->agent_ip.empty()) {
    msg.set_ip(options_->agent_ip);
  }
}

void TunnelClient::ListImage(ServerMessage &msg) {
  ClientMessage reply;
  reply.set_id(msg.id());
  DockerClient::GetInstance().ListImage(*msg.mutable_list_image(),
                                        *reply.mutable_list_image());
  Send(reply);
}

void TunnelClient::CreateImage(ServerMessage &msg) {
  ClientMessage reply;
  reply.set_id(msg.id());
  DockerClient::GetInstance().CreateImage(*msg.mutable_create_image(),
                                          *reply.mutable_create_image());
  Send(reply);
}

void TunnelClient::UpdateDiskThreshold(ServerMessage &msg) {
  const auto &request = msg.update_disk_threshold();
  ClientMessage reply;
  reply.set_id(msg.id());
  auto &result = *reply.mutable_update_disk_threshold();

  LOG(INFO) << "Disk threshold update received: server_id="
            << request.server_id()
            << ", threshold=" << request.disk_threshold_percent();

  if (!data_cleaner_) {
    result.set_code(1);
    result.set_message("Data cleaner not configured");
    result.set_effective_threshold_percent(0.0);
    Send(reply);
    return;
  }

  if (!data_cleaner_->UpdateThreshold(request.disk_threshold_percent())) {
    result.set_code(2);
    result.set_message("Invalid threshold range, expected (0, 1]");
  } else {
    result.set_code(0);
    result.set_message("Disk cleanup threshold updated");
  }
  result.set_effective_threshold_percent(data_cleaner_->GetThreshold());
  Send(reply);
}

bool TunnelClient::Dispatch(ServerMessage &msg) {
  switch (msg.payload_case()) {
    case ServerMessage::kCreateContainer:
      CreateContainer(msg);
      break;
    case ServerMessage::kStartContainer:
      StartContainer(msg);
      break;
    case ServerMessage::kStopContainer:
      StopContainer(msg);
      break;
    case ServerMessage::kRestartContainer:
      RestartContainer(msg);
      break;
    case ServerMessage::kDeleteContainer:
      DeleteContainer(msg);
      break;
    case ServerMessage::kUpdateDiskThreshold:
      UpdateDiskThreshold(msg);
      break;
    case ServerMessage::kPublishModelMeta: {
      const auto reply = ModelPublishContext::ReceiveMeta(pending_, msg);
      if (reply) {
        Send(*reply);
      }
      break;
    }
    case ServerMessage::kPublishModelChunk: {
      const auto reply = ModelPublishContext::ReceiveChunk(pending_, msg);
      if (reply) {
        Send(*reply);
      }
      break;
    }
    case ServerMessage::kPublishModelEnd: {
      const auto reply = ModelPublishContext::ReceiveEnd(pending_, msg);
      Send(reply);
      break;
    }
    case ServerMessage::kListImage:
      ListImage(msg);
      break;
    case ServerMessage::kCreateImage:
      CreateImage(msg);
      break;
    case ServerMessage::kCreateWorkstation:
      CreateWorkstation(msg);
      break;
    case ServerMessage::kDeleteWorkstation:
      DeleteWorkstation(msg);
      break;
    default:
      return false;
  }
  return true;
}

}  // namespace greenseer
