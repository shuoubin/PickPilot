#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>

#include "agent.pb.h"
#include "bsoncxx/builder/basic/document.hpp"
#include "bsoncxx/json.hpp"
#include "container.pb.h"
#include "crow.h"
#include "google/protobuf/util/json_util.h"
#include "grpcpp/grpcpp.h"
#include "helper/mongodb_helper.hpp"
#include "model.pb.h"
#include "mongocxx/pool.hpp"
#include "server.pb.h"
#include "site.pb.h"
#include "threshold_sync_service.hpp"
#include "tunnel_registry.hpp"
#include "tunnel_server.hpp"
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

  // Server API
  void RegisterServerAPI();
  crow::status ListServerHandler(GetServerResponse &res);
  crow::status CreateServerHandler(const CreateServerRequest &req,
                                   CreateServerResponse &res);
  crow::status UpdateServerHandler(const UpdateServerRequest &req,
                                   UpdateServerResponse &res);
  crow::status DeleteServerHandler(const DeleteServerRequest &req,
                                   DeleteServerResponse &res);
  crow::status UpdateServerSettingsHandler(
      const UpdateServerSettingsRequest &req,
      UpdateServerSettingsResponse &res);
  crow::status ServerSleepHandler(const ServerSleepRequest &req,
                                  ServerSleepResponse &res);
  crow::status ServerWakeHandler(const ServerWakeRequest &req,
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
  crow::status ListSiteHandler(GetSiteResponse &res);

  // Workstation API
  void RegisterWorkstationAPI();
  crow::status ListWorkstationHandler(GetWorkstationResponse &res);
  crow::status CreateWorkstationHandler(const CreateWorkstationRequest &req,
                                        CreateWorkstationResponse &res);
  crow::status DeleteWorkstationHandler(const DeleteWorkstationRequest &req,
                                        DeleteWorkstationResponse &res);
  crow::status UpdateNecessiHandler(const UpdateNecessiRequest &req,
                                    UpdateNecessiResponse &res);

  static std::string MakeDockerAuthJson();

  static crow::status RequestRemoteVersion(
      const GetNecessiVersionListRequest &req,
      GetNecessiVersionListResponse &res);
  crow::status ListNecessiVersionHandler(
      const GetNecessiVersionListRequest &req,
      GetNecessiVersionListResponse &res);

  crow::status PullNecessiVersionHandler(const PullNecessiVersionRequest &req,
                                         PullNecessiVersionResponse &res);
  crow::status QueryUpdateVersionsHandler(const QueryUpdateVersionRequest &req,
                                          QueryUpdateVersionResponse &res);

  crow::status QueryProductionReportsHandler(
      const QueryProductionReportsRequest &req, ProductionReportsResponse &res);
  crow::status QueryProductionPeakHandler(const QueryProductionPeakRequest &req,
                                          ProductionPeakResponse &res);

  // Model publish (multipart)
  void RegisterModelAPI();
  crow::response PublishModelMultipartHandler(const crow::request &req);

  // Container API
  void RegisterContainerAPI();
  crow::status CreateContainerHandler(const CreateContainerRequest &req,
                                      CreateContainerResponse &res);
  crow::status StartContainerHandler(const StartContainerRequest &req,
                                     StartContainerResponse &res);
  crow::status StopContainerHandler(const StopContainerRequest &req,
                                    StopContainerResponse &res);
  crow::status RestartContainerHandler(const RestartContainerRequest &req,
                                       RestartContainerResponse &res);
  crow::status DeleteContainerHandler(const DeleteContainerRequest &req,
                                      DeleteContainerResponse &res);

  template <typename Request, typename Response>
  crow::response PostHandler(
      const crow::request &req,
      const std::function<crow::status(const Request &, Response &)> &handler);

  template <typename Response>
  crow::response GetHandler(
      const std::function<crow::status(Response &)> &handler);
};

/**
 * @brief Post Handler
 * 将请求的http请求体转换为protobuf消息，并调用handler处理
 * @param req Request
 * @param handler Handler
 * @return crow::response
 */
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

/**
 * @brief Get Handler
 * 调用handler处理，并返回响应
 * @param handler Handler
 * @return crow::response
 */
template <typename Response>
crow::response Server::GetHandler(
    const std::function<crow::status(Response &)> &handler) {
  Response response;
  crow::status status_code = handler(response);
  return ResponseMessage(response, status_code);
}

}  // namespace greenseer
