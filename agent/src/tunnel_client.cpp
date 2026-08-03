#include "tunnel_client.hpp"

#include <grpcpp/grpcpp.h>

#include <algorithm>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <unordered_map>

#include "absl/log/log.h"
#include "absl/strings/str_format.h"
#include "docker_container_util.hpp"
#include "system_usage.hpp"
#include "tunnel_message_util.hpp"
#include "vip_state.hpp"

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

class CompletionNotifier {
 public:
  explicit CompletionNotifier(std::atomic<int> *remaining,
                              std::condition_variable *wait_cv)
      : remaining_(remaining), wait_cv_(wait_cv) {}
  CompletionNotifier(const CompletionNotifier &) = delete;
  CompletionNotifier &operator=(const CompletionNotifier &) = delete;
  CompletionNotifier(CompletionNotifier &&) = delete;
  CompletionNotifier &operator=(CompletionNotifier &&) = delete;
  ~CompletionNotifier() {
    if (remaining_->fetch_sub(1) == 1) {
      wait_cv_->notify_one();
    }
  }

 private:
  std::atomic<int> *remaining_;
  std::condition_variable *wait_cv_;
};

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

  container_executor_.Start([](std::function<void()> task) { task(); });
}

std::shared_ptr<grpc::Channel> TunnelClient::CreateChannel() const {
  const std::string target =
      absl::StrFormat("%s:%d", options_->backend_host, options_->backend_port);
  grpc::ChannelArguments args;
  // Application heartbeats already keep the stream active; use relaxed HTTP/2
  // keepalive so the server is not forced to ACK aggressive client pings.
  args.SetInt(GRPC_ARG_KEEPALIVE_TIME_MS, 60 * 1000);
  args.SetInt(GRPC_ARG_KEEPALIVE_TIMEOUT_MS, 30 * 1000);
  args.SetInt(GRPC_ARG_KEEPALIVE_PERMIT_WITHOUT_CALLS, 1);
  args.SetInt(GRPC_ARG_HTTP2_MAX_PINGS_WITHOUT_DATA, 0);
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

std::vector<std::string> TunnelClient::ResolveVips() {
  return ReadActiveVipsFromStateDirCached(options_->vip_state_dir,
                                          &vip_state_cache_);
}

void TunnelClient::InvalidateVipStateCache() {
  greenseer::InvalidateVipStateCache(&vip_state_cache_);
  last_known_vips_.clear();
}

std::optional<std::string> TunnelClient::ResolveVip() {
  const auto vips = ResolveVips();
  if (vips.empty()) {
    return std::nullopt;
  }
  return vips.front();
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
    const int follow_up_in_seconds = follow_up_health_check_in_seconds_.load();
    if (follow_up_in_seconds > 0) {
      follow_up_health_check_in_seconds_.store(follow_up_in_seconds - 1);
      if (follow_up_in_seconds == 1) {
        last_health_check = now;
        SendHeartbeat(ClientMessage::kHealthCheck);
      }
    } else if (now - last_health_check >= idle_interval) {
      last_health_check = now;
      SendHeartbeat(ClientMessage::kHealthCheck);
    }

    {
      const std::lock_guard lock(pending_.Mutex());
      last_container_report = last_container_report_;
    }
    now = std::chrono::steady_clock::now();
    if (now - last_container_report >= container_interval) {
      ReportContainerState(true);
    }

    now = std::chrono::steady_clock::now();
    if (now - last_res_report >= res_interval) {
      last_res_report = now;
      SendHeartbeat(ClientMessage::kResourceReport);
    }
  }
}

void TunnelClient::SendHeartbeat(ClientMessage::PayloadCase payload_case) {
  ClientMessage request;
  request.set_id(pending_.NextId());
  switch (payload_case) {
    case ClientMessage::kHealthCheck:
      QueryHealthInfo(*request.mutable_health_check());
      break;
    case ClientMessage::kResourceReport:
      QueryServerResourceUsage(*request.mutable_resource_report());
      break;
    default:
      return;
  }
  Send(request);
}

void TunnelClient::RequestFollowUpHealthCheck(int delay_seconds) {
  if (delay_seconds <= 0) {
    return;
  }
  follow_up_health_check_in_seconds_.store(delay_seconds);
}

void TunnelClient::StartDispatchWorker() {
  dispatch_queue_.Start([this](ServerMessage msg) {
    if (!Dispatch(msg)) {
      pending_.SetReply(msg);
    }
  });
}

void TunnelClient::StopDispatchWorker() { dispatch_queue_.Stop(); }

void TunnelClient::EnqueueServerMessage(ServerMessage msg) {
  dispatch_queue_.Enqueue(std::move(msg));
}

ContainerOpResult TunnelClient::RunContainerOps(
    const std::vector<std::string> &names,
    const std::function<bool(const std::string &)> &container_op,
    const char *error_prefix) {
  ContainerOpResult result;
  if (names.empty()) {
    return result;
  }

  std::mutex error_mutex;
  std::atomic<int> success_count{0};
  std::atomic<int> remaining{static_cast<int>(names.size())};
  std::mutex wait_mutex;
  std::condition_variable wait_cv;

  for (const auto &name : names) {
    container_executor_.Enqueue([&, name]() {
      const CompletionNotifier notifier{&remaining, &wait_cv};

      if (!container_op(name)) {
        const std::lock_guard lock(error_mutex);
        result.errors += std::string(error_prefix) + name + "; ";
        return;
      }
      success_count.fetch_add(1);
    });
  }

  std::unique_lock lock(wait_mutex);
  wait_cv.wait(lock, [&] { return remaining.load() == 0; });
  result.success_count = success_count.load();
  return result;
}

bool TunnelClient::Send(const ClientMessage &msg) {
  const std::lock_guard lock(write_mutex_);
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
  auto future = pending_.AsyncWaitForReply(msg_id);
  auto cancel_guard = pending_.MakeCancelGuard(msg_id);
  if (!Send(request)) {
    return std::nullopt;
  }
  if (future.wait_for(timeout) != std::future_status::ready) {
    return std::nullopt;
  }
  ServerMessage reply = future.get();
  cancel_guard.Disable();
  if (reply.payload_case() != expected_reply) {
    return std::nullopt;
  }
  return reply;
}

grpc::Status TunnelClient::FinishStream() {
  const std::lock_guard lock(write_mutex_);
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
  context_ = std::make_unique<grpc::ClientContext>();
  stream_ = stub->Connect(context_.get());

  ClientMessage reg_msg;
  reg_msg.set_id(0);
  QueryHealthInfo(*reg_msg.mutable_register_()->mutable_health_check());
  const auto &health = reg_msg.register_().health_check();
  if (health.vips().empty()) {
    if (IsHostSleeping()) {
      LOG(INFO) << "Tunnel connecting while host sleeping (no vip yet)";
    } else {
      LOG(WARNING) << "Tunnel connecting without vip; apply VIP config after "
                      "registration";
    }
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
            << " vips=" << (health.vips().empty() ? "<none>" : health.vips(0));

  StartDispatchWorker();
  heartbeat_running_.store(true);
  std::thread heartbeat_thread([this] { HeartbeatLoop(); });

  ServerMessage msg;
  while (running_.load()) {
    if (!stream_ || !stream_->Read(&msg)) {
      break;
    }
    if (IsServerInitiatedRequest(msg)) {
      EnqueueServerMessage(std::move(msg));
    } else {
      pending_.SetReply(msg);
    }
  }

  heartbeat_running_.store(false);
  follow_up_health_check_in_seconds_.store(0);
  if (heartbeat_thread.joinable()) {
    heartbeat_thread.join();
  }
  StopDispatchWorker();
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
  const std::lock_guard lock(write_mutex_);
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
  if (IsHostSleeping()) {
    msg.set_status(ServerState::SERVER_STATE_SLEEPING);
  } else {
    msg.set_status(ServerState::SERVER_STATE_ONLINE);
  }

  const auto vips = ResolveVips();
  for (const auto &vip : vips) {
    msg.add_vips(vip);
  }
  if (!options_->agent_ip.empty()) {
    msg.set_ip(options_->agent_ip);
  }

  if (!IsHostSleeping() && mongodb_helper_) {
    const auto docker_containers =
        ListNecessiContainers(options_->necessi_container_prefix);
    bool started_any = false;

    std::unordered_map<std::string, ContainerState> name_to_state;
    if (docker_containers) {
      name_to_state.reserve(docker_containers->size());
      for (const auto &[name, state] : *docker_containers) {
        name_to_state.emplace(name, state);
      }
    }

    for (const auto &vip : vips) {
      if (last_known_vips_.count(vip) != 0) {
        continue;
      }

      ContainerStateReportRequest report;
      if (!mongodb_helper_->ListContainer(vip, report) || !docker_containers) {
        LOG(ERROR) << "VIP takeover: failed to resolve containers for " << vip;
        continue;
      }

      for (const auto &container : report.containers()) {
        const auto iter = name_to_state.find(container.name());
        if (iter != name_to_state.end() && IsStoppedLike(iter->second) &&
            StartContainerByName(container.name())) {
          LOG(INFO) << "VIP takeover: started " << container.name() << " for "
                    << vip;
          started_any = true;
        }
      }
    }

    if (started_any) {
      ReportContainerState(true);
    }
  }

  last_known_vips_ = {vips.begin(), vips.end()};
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
    case ServerMessage::kServerSleep:
      ServerSleep(msg);
      break;
    case ServerMessage::kServerWake:
      ServerWake(msg);
      break;
    case ServerMessage::kDeployVipConfig:
      DeployVipConfig(msg);
      break;
    default:
      return false;
  }
  return true;
}

}  // namespace greenseer
