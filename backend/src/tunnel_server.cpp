#include "tunnel_server.hpp"

#include <vector>

#include "absl/log/log.h"
#include "absl/strings/str_format.h"
#include "tunnel_connection.hpp"
#include "tunnel_health_util.hpp"
#include "tunnel_message_util.hpp"

namespace greenseer {

TunnelServer::TunnelServer(TunnelRegistry *registry,
                           std::unique_ptr<TunnelServerOptions> options)
    : registry_(registry),
      options_(std::move(options)),
      thread_pool_(std::make_unique<ThreadPool>(8)) {}

TunnelServer::~TunnelServer() { Stop(); }

std::shared_ptr<grpc::ServerCredentials> TunnelServer::MakeServerCredentials()
    const {
  if (!options_->use_tls) {
    return grpc::InsecureServerCredentials();
  }
  grpc::SslServerCredentialsOptions ssl_opts;
  ssl_opts.pem_root_certs = ReadFileContents(options_->tls_client_ca);
  grpc::SslServerCredentialsOptions::PemKeyCertPair key_cert;
  key_cert.private_key = ReadFileContents(options_->tls_key);
  key_cert.cert_chain = ReadFileContents(options_->tls_cert);
  ssl_opts.pem_key_cert_pairs.push_back(std::move(key_cert));
  ssl_opts.client_certificate_request =
      GRPC_SSL_REQUEST_AND_REQUIRE_CLIENT_CERTIFICATE_AND_VERIFY;
  return grpc::SslServerCredentials(ssl_opts);
}

bool TunnelServer::Start() {
  if (server_) {
    return true;
  }

  const std::string address = absl::StrFormat("0.0.0.0:%d", options_->port);
  grpc::ServerBuilder builder;
  builder.AddChannelArgument(GRPC_ARG_KEEPALIVE_TIME_MS, 60 * 1000);
  builder.AddChannelArgument(GRPC_ARG_KEEPALIVE_TIMEOUT_MS, 30 * 1000);
  builder.AddChannelArgument(GRPC_ARG_KEEPALIVE_PERMIT_WITHOUT_CALLS, 1);
  builder.AddChannelArgument(GRPC_ARG_HTTP2_MAX_PINGS_WITHOUT_DATA, 0);
  builder.AddListeningPort(address, MakeServerCredentials(), nullptr);
  builder.RegisterService(this);
  server_ = builder.BuildAndStart();
  if (!server_) {
    LOG(ERROR) << "Failed to start tunnel gRPC server on " << address;
    return false;
  }
  LOG(INFO) << "Tunnel gRPC server listening on " << address
            << (options_->use_tls ? " (mTLS)" : " (insecure)");
  return true;
}

void TunnelServer::Stop() {
  if (server_) {
    server_->Shutdown();
    server_.reset();
  }
}

void TunnelServer::Wait() {
  if (server_) {
    server_->Wait();
  }
}

grpc::Status TunnelServer::Connect(
    grpc::ServerContext * /*context*/,
    grpc::ServerReaderWriter<ServerMessage, ClientMessage> *stream) {
  ClientMessage msg;
  if (!stream->Read(&msg)) {
    return grpc::Status::OK;
  }
  if (!msg.has_register_()) {
    LOG(WARNING) << "Client rejected: first message must be Register";
    return grpc::Status(grpc::StatusCode::CANCELLED,
                        "expected Register message");
  }
  const auto first_health =
      std::move(*msg.mutable_register_()->mutable_health_check());
  if (first_health.ip().empty()) {
    LOG(WARNING) << "Client rejected: empty ip";
    return grpc::Status(grpc::StatusCode::CANCELLED, "expected valid ip");
  }

  const auto connection =
      std::make_shared<TunnelConnection>(stream, first_health);
  const auto vips = CollectHealthVips(first_health);

  if (!registry_->UpdateConnection(first_health.ip(), vips, connection)) {
    LOG(WARNING) << "Client rejected: ip or vip already connected";
    return grpc::Status(grpc::StatusCode::CANCELLED,
                        "ip or vip already connected");
  }
  LOG(INFO) << "Client connected: ip=" << first_health.ip()
            << " vips=" << (vips.empty() ? "<none>" : vips.front());

  while (connection->ReadInbound(msg)) {
    connection->TouchActivity();
    if (ClassifyTunnelMessage(msg.payload_case()) ==
        TunnelMessageKind::ClientReplyServer) {
      connection->SetReply(msg);
    } else {
      thread_pool_->EnqueueTask(
          [this, msg = std::move(msg), connection]() mutable {
            connection->Dispatch(msg, this);
          });
    }
  }

  const auto disconnected_vips =
      CollectHealthVips(connection->CurrentHealthInfo());
  LOG(INFO) << "Client disconnected: ip="
            << connection->CurrentHealthInfo().ip() << " vips="
            << (disconnected_vips.empty() ? "<none>"
                                          : disconnected_vips.front());
  connection->Shutdown();

  registry_->Unregister(connection);
  return grpc::Status::OK;
}

}  // namespace greenseer
