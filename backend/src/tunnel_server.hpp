#pragma once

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

class TunnelServer final : public TunnelService::Service {
 public:
  TunnelServer(TunnelRegistry *registry,
               std::unique_ptr<TunnelServerOptions> options);
  ~TunnelServer();

  bool Start();
  void Stop();
  void Wait();

  grpc::Status Connect(
      grpc::ServerContext *context,
      grpc::ServerReaderWriter<ServerMessage, ClientMessage> *stream) override;

  TunnelRegistry *Registry() const { return registry_; }

 private:
  std::shared_ptr<grpc::ServerCredentials> MakeServerCredentials() const;

  TunnelRegistry *registry_;
  std::unique_ptr<TunnelServerOptions> options_;
  std::unique_ptr<grpc::Server> server_;
};

}  // namespace greenseer
