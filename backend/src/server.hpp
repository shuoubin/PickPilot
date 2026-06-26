#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <unordered_map>

#include "agent.pb.h"
#include "bsoncxx/builder/basic/document.hpp"
#include "bsoncxx/json.hpp"
#include "container.pb.h"
#include "crow.h"
#include "google/protobuf/util/json_util.h"
#include "grpcpp/grpcpp.h"
#include "helper/agent_node_manager.hpp"
#include "helper/mongodb_helper.hpp"
#include "model.pb.h"
#include "mongocxx/pool.hpp"
#include "server.pb.h"
#include "tunnel_registry.hpp"
#include "tunnel_server.hpp"
#include "workstation.pb.h"

namespace greenseer {

constexpr int kGrpcTimeout = 10;
constexpr int kGrpcPublishModelTimeoutSeconds = 600;
constexpr int64_t kHttpTimeoutSeconds = 10;

inline std::unique_ptr<grpc::ClientContext> CreateGrpcClientContext() {
  auto context = std::make_unique<grpc::ClientContext>();
  context->set_deadline(std::chrono::system_clock::now() +
                        std::chrono::seconds(kGrpcTimeout));
  return context;
}

class Server {
 public:
  Server(const std::string &mongodb_uri, int port = 8080,
         TunnelServerOptions tunnel_options = {},
         int agent_offline_seconds = 45);
  virtual ~Server();
  void Start();
  void Stop();

 private:
  std::atomic<bool> running_{false};
  std::unique_ptr<crow::SimpleApp> app_ = std::make_unique<crow::SimpleApp>();
  std::unique_ptr<MongodbHelper> mongodb_helper_;
  std::unique_ptr<TunnelRegistry> tunnel_registry_;
  std::unique_ptr<TunnelServer> tunnel_server_;
  std::unique_ptr<AgentNodeManager> agent_node_manager_ =
      std::make_unique<AgentNodeManager>();
  std::unordered_map<std::string, double> server_threshold_synced_;
  std::mutex server_threshold_mutex_;

  google::protobuf::util::JsonPrintOptions json_print_options_;

  crow::response ResponseMessage(const google::protobuf::Message &message,
                                 int status_code = crow::status::OK);
  void RegisterRouter();

  std::shared_ptr<Agent::Stub> GetAgentStubForWorkstation(
      const std::string &workstation_id);

  // Server API
  void RegisterServerAPI();
  crow::status ListServerHandler(GetServerResponse &res);
  crow::status CreateServerHandler(const CreateServerRequest &req,
                                   CreateServerResponse &res);
  crow::status UpdateServerHandler(const UpdateServerRequest &req,
                                   UpdateServerResponse &res);
  crow::status DeleteServerHandler(const DeleteServerRequest &req,
                                   DeleteServerResponse &res);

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
