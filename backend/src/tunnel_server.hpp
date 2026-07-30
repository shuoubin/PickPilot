#pragma once

#include <functional>
#include <memory>
#include <string>

#include "grpcpp/grpcpp.h"
#include "tunnel_registry.hpp"

namespace greenseer {

struct TunnelServerOptions {
  uint16_t port = 50052;
  std::string tls_cert;
  std::string tls_key;
  std::string tls_client_ca;
  bool use_tls = true;
};

class TunnelConnection;

class TunnelServer final : public TunnelService::Service {
 public:
  using ConnectionCallback =
      std::function<void(const std::string &host_ip,
                         const std::shared_ptr<TunnelConnection> &connection)>;

  TunnelServer(TunnelRegistry *registry,
               std::unique_ptr<TunnelServerOptions> options);
  ~TunnelServer();

  bool Start();
  void Stop();
  void Wait();

  void SetOnConnected(ConnectionCallback callback);

  grpc::Status Connect(
      grpc::ServerContext *context,
      grpc::ServerReaderWriter<ServerMessage, ClientMessage> *stream) override;

  TunnelRegistry *Registry() const { return registry_; }

 private:
  std::shared_ptr<grpc::ServerCredentials> MakeServerCredentials() const;

  TunnelRegistry *registry_;
  std::unique_ptr<TunnelServerOptions> options_;
  std::unique_ptr<grpc::Server> server_;
  ConnectionCallback on_connected_;
};

}  // namespace greenseer
