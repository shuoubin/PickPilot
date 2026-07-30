#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "agent.pb.h"
#include "bsoncxx/builder/basic/document.hpp"
#include "bsoncxx/json.hpp"
#include "container.pb.h"
#include "crow.h"
#include "google/protobuf/util/json_util.h"
#include "grpcpp/grpcpp.h"
#include "helper/auth_context.hpp"
#include "helper/auth_helper.hpp"
#include "helper/mongodb_helper.hpp"
#include "model.pb.h"
#include "mongocxx/pool.hpp"
#include "server.pb.h"
#include "site.pb.h"
#include "threshold_sync_service.hpp"
#include "tunnel_registry.hpp"
#include "tunnel_server.hpp"
#include "user.pb.h"
#include "worker_queue.hpp"
#include "workstation.pb.h"

namespace greenseer {

constexpr int64_t kHttpTimeoutSeconds = 10;

class Server {
 public:
  Server(const std::string &mongodb_uri, int port,
         std::unique_ptr<TunnelServerOptions> tunnel_options,
         int agent_offline_seconds);
  virtual ~Server();
  void Start();
  void Stop();

 private:
  std::atomic<bool> running_{false};
  std::unique_ptr<crow::SimpleApp> app_ = std::make_unique<crow::SimpleApp>();
  std::unique_ptr<MongodbHelper> mongodb_helper_;
  std::unique_ptr<TunnelRegistry> tunnel_registry_;
  std::unique_ptr<TunnelServer> tunnel_server_;
  BackgroundExecutor background_executor_;
  std::unique_ptr<ThresholdSyncService> threshold_sync_service_;

  google::protobuf::util::JsonPrintOptions json_print_options_;

  crow::response ResponseMessage(const google::protobuf::Message &message,
                                 int status_code = crow::status::OK);
  void RegisterRouter();
  void BootstrapAdminIfNeeded();

  static std::optional<AuthContext> ParseAuthContext(const crow::request &req);
  static std::optional<std::string_view> SiteFilterFor(const AuthContext &auth);
  static bool EnsureWriteAccess(const AuthContext &auth);
  bool EnsureWorkstationAccess(const AuthContext &auth,
                               const std::string &workstation_id) const;

  // User API
  void RegisterUserAPI();
  crow::status LoginHandler(const LoginRequest &req, LoginResponse &res);
  crow::status GetCurrentUserHandler(const AuthContext &auth,
                                     GetCurrentUserResponse &res);
  crow::status ListUsersHandler(const AuthContext &auth,
                                ListUsersResponse &res);
  crow::status CreateUserHandler(const AuthContext &auth,
                                 const CreateUserRequest &req,
                                 CreateUserResponse &res);
  crow::status UpdateUserHandler(const AuthContext &auth,
                                 const UpdateUserRequest &req,
                                 UpdateUserResponse &res);
  crow::status DeleteUserHandler(const AuthContext &auth,
                                 const DeleteUserRequest &req,
                                 DeleteUserResponse &res);

  // Server API
  void RegisterServerAPI();
  crow::status ListServerHandler(const AuthContext &auth,
                                 GetServerResponse &res);
  crow::status CreateServerHandler(const AuthContext &auth,
                                   const CreateServerRequest &req,
                                   CreateServerResponse &res);
  crow::status UpdateServerHandler(const AuthContext &auth,
                                   const UpdateServerRequest &req,
                                   UpdateServerResponse &res);
  crow::status DeleteServerHandler(const AuthContext &auth,
                                   const DeleteServerRequest &req,
                                   DeleteServerResponse &res);
  crow::status UpdateServerSettingsHandler(
      const AuthContext &auth, const UpdateServerSettingsRequest &req,
      UpdateServerSettingsResponse &res);
  crow::status ServerSleepHandler(const AuthContext &auth,
                                  const ServerSleepRequest &req,
                                  ServerSleepResponse &res);
  crow::status ServerWakeHandler(const AuthContext &auth,
                                 const ServerWakeRequest &req,
                                 ServerWakeResponse &res);

  crow::status SaveVipConfigToDatabase(
      const std::string &server_id,
      const google::protobuf::RepeatedPtrField<VipConfig> &configs,
      std::string &message);
  crow::status ApplyVipConfigToAgent(const std::string &server_id,
                                     std::string &message);

  std::shared_ptr<TunnelConnection> GetConnectionForServer(
      const std::string &server_id, ServerInfo &server_info,
      std::string &error_message);
  std::shared_ptr<TunnelConnection> ResolveAgentConnection(
      const std::string &server_id, ServerInfo &server_info,
      std::string &error_message, crow::status &error_status);
  static bool IsAgentResultAcceptable(int32_t code);
  void RegisterSiteAPI();
  crow::status ListSiteHandler(const AuthContext &auth, GetSiteResponse &res);

  // Workstation API
  void RegisterWorkstationAPI();
  crow::status ListWorkstationHandler(const AuthContext &auth,
                                      GetWorkstationResponse &res);
  crow::status CreateWorkstationHandler(const AuthContext &auth,
                                        const CreateWorkstationRequest &req,
                                        CreateWorkstationResponse &res);
  crow::status DeleteWorkstationHandler(const AuthContext &auth,
                                        const DeleteWorkstationRequest &req,
                                        DeleteWorkstationResponse &res);
  crow::status UpdateNecessiHandler(const AuthContext &auth,
                                    const UpdateNecessiRequest &req,
                                    UpdateNecessiResponse &res);

  static std::string MakeDockerAuthJson();

  static crow::status RequestRemoteVersion(
      const GetNecessiVersionListRequest &req,
      GetNecessiVersionListResponse &res);
  crow::status ListNecessiVersionHandler(
      const AuthContext &auth, const GetNecessiVersionListRequest &req,
      GetNecessiVersionListResponse &res);

  crow::status PullNecessiVersionHandler(const AuthContext &auth,
                                         const PullNecessiVersionRequest &req,
                                         PullNecessiVersionResponse &res);
  crow::status QueryUpdateVersionsHandler(const AuthContext &auth,
                                          const QueryUpdateVersionRequest &req,
                                          QueryUpdateVersionResponse &res);

  crow::status QueryProductionReportsHandler(
      const AuthContext &auth, const QueryProductionReportsRequest &req,
      ProductionReportsResponse &res);
  crow::status QueryProductionPeakHandler(const AuthContext &auth,
                                          const QueryProductionPeakRequest &req,
                                          ProductionPeakResponse &res);

  // Model publish (multipart)
  void RegisterModelAPI();
  crow::response PublishModelMultipartHandler(const crow::request &req,
                                              const AuthContext &auth);

  // Container API
  void RegisterContainerAPI();
  crow::status CreateContainerHandler(const AuthContext &auth,
                                      const CreateContainerRequest &req,
                                      CreateContainerResponse &res);
  crow::status StartContainerHandler(const AuthContext &auth,
                                     const StartContainerRequest &req,
                                     StartContainerResponse &res);
  crow::status StopContainerHandler(const AuthContext &auth,
                                    const StopContainerRequest &req,
                                    StopContainerResponse &res);
  crow::status RestartContainerHandler(const AuthContext &auth,
                                       const RestartContainerRequest &req,
                                       RestartContainerResponse &res);
  crow::status DeleteContainerHandler(const AuthContext &auth,
                                      const DeleteContainerRequest &req,
                                      DeleteContainerResponse &res);

  template <typename Request, typename Response>
  crow::response PostHandler(
      const crow::request &req,
      const std::function<crow::status(const Request &, Response &)> &handler);

  template <typename Response>
  crow::response GetHandler(
      const std::function<crow::status(Response &)> &handler);

  template <typename Response>
  crow::response AuthenticatedGetHandler(
      const crow::request &req,
      const std::function<crow::status(const AuthContext &, Response &)>
          &handler);

  template <typename Request, typename Response>
  crow::response AuthenticatedPostHandler(
      const crow::request &req, bool require_write,
      const std::function<crow::status(const AuthContext &, const Request &,
                                       Response &)> &handler);

  template <typename Request, typename Response>
  crow::response AuthenticatedAdminPostHandler(
      const crow::request &req,
      const std::function<crow::status(const AuthContext &, const Request &,
                                       Response &)> &handler);
};

template <typename Request, typename Response>
crow::response Server::PostHandler(
    const crow::request &req,
    const std::function<crow::status(const Request &, Response &)> &handler) {
  using google::protobuf::util::JsonStringToMessage;
  Request request;
  Response response;
  if (!JsonStringToMessage(req.body, &request).ok()) {
    return crow::response(crow::status::BAD_REQUEST);
  }

  crow::status status_code = handler(request, response);
  return ResponseMessage(response, status_code);
}

template <typename Response>
crow::response Server::GetHandler(
    const std::function<crow::status(Response &)> &handler) {
  Response response;
  crow::status status_code = handler(response);
  return ResponseMessage(response, status_code);
}

template <typename Response>
crow::response Server::AuthenticatedGetHandler(
    const crow::request &req,
    const std::function<crow::status(const AuthContext &, Response &)>
        &handler) {
  const auto auth = ParseAuthContext(req);
  if (!auth.has_value()) {
    return crow::response(crow::status::UNAUTHORIZED);
  }
  Response response;
  const crow::status status_code = handler(*auth, response);
  return ResponseMessage(response, status_code);
}

template <typename Request, typename Response>
crow::response Server::AuthenticatedPostHandler(
    const crow::request &req, bool require_write,
    const std::function<crow::status(const AuthContext &, const Request &,
                                     Response &)> &handler) {
  const auto auth = ParseAuthContext(req);
  if (!auth.has_value()) {
    return crow::response(crow::status::UNAUTHORIZED);
  }
  if (require_write && !EnsureWriteAccess(*auth)) {
    return crow::response(crow::status::FORBIDDEN);
  }

  using google::protobuf::util::JsonStringToMessage;
  Request request;
  Response response;
  if (!JsonStringToMessage(req.body, &request).ok()) {
    return crow::response(crow::status::BAD_REQUEST);
  }

  const crow::status status_code = handler(*auth, request, response);
  return ResponseMessage(response, status_code);
}

template <typename Request, typename Response>
crow::response Server::AuthenticatedAdminPostHandler(
    const crow::request &req,
    const std::function<crow::status(const AuthContext &, const Request &,
                                     Response &)> &handler) {
  const auto auth = ParseAuthContext(req);
  if (!auth.has_value()) {
    return crow::response(crow::status::UNAUTHORIZED);
  }
  if (!auth->IsAdmin()) {
    return crow::response(crow::status::FORBIDDEN);
  }

  using google::protobuf::util::JsonStringToMessage;
  Request request;
  Response response;
  if (!JsonStringToMessage(req.body, &request).ok()) {
    return crow::response(crow::status::BAD_REQUEST);
  }

  const crow::status status_code = handler(*auth, request, response);
  return ResponseMessage(response, status_code);
}

}  // namespace greenseer
