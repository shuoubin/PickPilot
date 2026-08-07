#include <array>
#include <cstdint>
#include <ctime>
#include <memory>
#include <string_view>
#include <unordered_map>

#include "absl/flags/flag.h"
#include "absl/log/log.h"
#include "flags.hpp"
#include "google/protobuf/util/json_util.h"
#include "grab_data_detail.pb.h"
#include "necessi_container_name.hpp"
#include "server.hpp"
#include "util/curl_raii.hpp"

namespace greenseer {

namespace {

constexpr std::string_view kDefaultHostPath = "/data/necessi";
constexpr std::string_view kDefaultContainerPath = "/workspaces/necessi";

constexpr std::string_view kNecessiJihuPrefix =
    "registry.jihulab.com/yincheng/necessi/release";
constexpr std::string_view kNecessiJihuRegistry = "registry.jihulab.com";

constexpr std::string_view kUrlJihuAuth =
    "https://jihulab.com/jwt/"
    "auth?service=container_registry&scope=repository:yincheng/necessi/"
    "release:pull";
constexpr std::string_view kUrlJihuTagList =
    "https://registry.jihulab.com/v2/yincheng/necessi/release/tags/list";

constexpr int kGrpcPullImageTimeoutSeconds = 600;

constexpr std::string_view kNecessiContainerNamePrefix = "necessi_";

constexpr int32_t kNecessiShmSizeMb = 1 * 1024 * 1024;
constexpr std::string_view kNecessiRestartPolicy = "unless-stopped";

/// Compare dot-separated numeric versions; positive if ver_a > ver_b.
int CompareDotVersions(std::string_view ver_a, std::string_view ver_b) {
  while (!ver_a.empty() || !ver_b.empty()) {
    const auto dot_a = ver_a.find('.');
    const auto dot_b = ver_b.find('.');
    const int num_a = dot_a == std::string_view::npos
                          ? (ver_a.empty() ? 0 : std::stoi(std::string(ver_a)))
                          : std::stoi(std::string(ver_a.substr(0, dot_a)));
    const int num_b = dot_b == std::string_view::npos
                          ? (ver_b.empty() ? 0 : std::stoi(std::string(ver_b)))
                          : std::stoi(std::string(ver_b.substr(0, dot_b)));
    if (num_a != num_b) {
      return num_a - num_b;
    }
    ver_a = dot_a == std::string_view::npos ? "" : ver_a.substr(dot_a + 1);
    ver_b = dot_b == std::string_view::npos ? "" : ver_b.substr(dot_b + 1);
  }
  return 0;
}

}  // namespace

crow::status Server::ListWorkstationHandler(const AuthContext &auth,
                                            GetWorkstationResponse &res) {
  if (!mongodb_helper_->ListWorkstations(res, SiteFilterFor(auth))) {
    return crow::status::INTERNAL_SERVER_ERROR;
  }

  // Cache container states per connection to avoid repeated copies
  std::unordered_map<std::shared_ptr<TunnelConnection>,
                     std::vector<std::pair<std::string, ContainerState>>>
      state_cache;

  for (auto &workstation : *res.mutable_workstations()) {
    const auto connection = tunnel_registry_->GetByVip(workstation.vip());
    if (!connection) {
      continue;
    }

    auto [iter, inserted] = state_cache.try_emplace(connection);
    if (inserted) {
      iter->second = connection->CurrentContainerStates();
    }

    // Find containers matching necessi_{workstation_name}_*
    std::string best_name;
    std::string best_version;
    ContainerState best_state = CONTAINER_STATE_UNSPECIFIED;
    for (const auto &[name, state] : iter->second) {
      const auto parts =
          ParseNecessiContainerName(name, kNecessiContainerNamePrefix);
      if (!parts || parts->workstation_name != workstation.name()) {
        continue;
      }
      if (best_name.empty() ||
          CompareDotVersions(parts->version, best_version) > 0) {
        best_name = name;
        best_version = parts->version;
        best_state = state;
      }
    }

    if (!best_name.empty()) {
      auto *container = workstation.mutable_container();
      container->set_name(best_name);
      container->set_status(best_state);
    }
  }

  return crow::status::OK;
}

crow::status Server::CreateWorkstationHandler(
    const AuthContext & /*auth*/, const CreateWorkstationRequest &req,
    CreateWorkstationResponse &res) {
  if (req.vip().empty()) {
    res.set_message("创建工位时必须提供有效的vip");
    return crow::status::BAD_REQUEST;
  }

  const auto connection = tunnel_registry_->GetByVip(req.vip());
  if (!connection) {
    res.set_message("agent未连接");
    return crow::status::SERVICE_UNAVAILABLE;
  }

  auto result = connection->CreateWorkstation(req);
  if (!result) {
    res.set_message("agent无响应");
    LOG(ERROR) << "Create workstation failed: agent not responding";
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  res = std::move(*result->mutable_response());
  const auto status = static_cast<crow::status>(result->code());
  if (status == crow::status::CREATED && !res.id().empty()) {
    if (!mongodb_helper_->InsertWorkstation(req, res.id())) {
      LOG(ERROR) << "MongoDB InsertWorkstation failed: " << res.id();
    }
  }
  return status;
}

crow::status Server::DeleteWorkstationHandler(
    const AuthContext & /*auth*/, const DeleteWorkstationRequest &req,
    DeleteWorkstationResponse &res) {
  WorkstationInfo workstation;
  if (!mongodb_helper_->GetWorkstation(req.id(), workstation)) {
    return crow::status::NOT_FOUND;
  }

  const auto connection = tunnel_registry_->GetByVip(req.vip());
  if (!connection) {
    res.set_message("agent未连接");
    return crow::status::SERVICE_UNAVAILABLE;
  }

  auto result = connection->DeleteWorkstation(req);
  if (!result) {
    res.set_message("agent无响应");
    LOG(ERROR) << "Delete workstation failed: agent not responding";
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  res = std::move(*result->mutable_response());
  const auto status = static_cast<crow::status>(result->code());
  if (status == crow::status::NO_CONTENT) {
    if (!mongodb_helper_->DeleteWorkstation(req)) {
      LOG(ERROR) << "MongoDB DeleteWorkstation failed: " << req.id();
    }
  }
  return status;
}

crow::status Server::UpdateNecessiHandler(const AuthContext &auth,
                                          const UpdateNecessiRequest &req,
                                          UpdateNecessiResponse &res) {
  WorkstationInfo info;
  if (!mongodb_helper_->GetWorkstation(req.workstation_id(), info)) {
    return crow::status::NOT_FOUND;
  }

  const std::string version = req.version().empty() ? "latest" : req.version();
  const std::string container_name =
      std::string(kNecessiContainerNamePrefix) + info.name() + "_" + version;

  // Find current container from agent-reported states (not MongoDB)
  std::string current_container_name;
  std::string previous_version;
  const auto connection = tunnel_registry_->GetByVip(info.vip());
  if (connection) {
    for (const auto &[name, state] : connection->CurrentContainerStates()) {
      const auto parts =
          ParseNecessiContainerName(name, kNecessiContainerNamePrefix);
      if (parts && parts->workstation_name == info.name()) {
        current_container_name = name;
        previous_version = parts->version;
        break;
      }
    }
  }

  if (!current_container_name.empty()) {
    DeleteContainerRequest del_req;
    del_req.set_id(current_container_name);
    del_req.set_workstation_id(req.workstation_id());
    del_req.set_vip(info.vip());
    DeleteContainerResponse del_res;
    DeleteContainerHandler(auth, del_req, del_res);
  }

  CreateContainerRequest create_req;
  create_req.set_name(container_name);
  create_req.set_image(std::string(kNecessiJihuPrefix) + ":" + version);
  create_req.set_workstation_id(req.workstation_id());
  create_req.set_vip(info.vip());
  create_req.set_network(NETWORK_MODE_HOST);
  create_req.set_gpus("all");
  create_req.set_restart(std::string(kNecessiRestartPolicy));
  create_req.set_memory(absl::GetFlag(FLAGS_necessi_memory_mb));
  create_req.set_shm_size(kNecessiShmSizeMb);

  // Volumes
  const std::string host_base = absl::GetFlag(FLAGS_necessi_host_path);
  const std::string container_base =
      absl::GetFlag(FLAGS_necessi_container_path);

  create_req.add_volumes(host_base + "/data/" + info.name() + ":" +
                         container_base + "/data/" + info.id());
  create_req.add_volumes(host_base + "/logs/" + info.name() + ":" +
                         container_base + "/logs/" + info.id());
  create_req.add_volumes(host_base + "/models/:" + container_base + "/models");
  create_req.add_volumes(host_base + "/configs/:" + container_base +
                         "/configs");

  // Env
  for (const auto &env : info.envs()) {
    create_req.add_env(env);
  }
  create_req.add_env("WORKSTATION_ID=" + info.id());

  CreateContainerResponse create_res;
  crow::status status = CreateContainerHandler(auth, create_req, create_res);
  if (status != crow::status::CREATED) {
    res.set_message(create_res.message());
    LOG(ERROR) << "Create necessi container failed: " << create_res.message();
    return status;
  }

  res.set_container_id(create_res.id());

  // Start the container
  StartContainerRequest start_req;
  start_req.set_id(create_res.id());
  start_req.set_workstation_id(req.workstation_id());
  start_req.set_vip(info.vip());
  StartContainerResponse start_res;
  status = StartContainerHandler(auth, start_req, start_res);
  if (status != crow::status::OK && status != crow::status::NO_CONTENT) {
    res.set_message(start_res.message());
    LOG(ERROR) << "Start necessi container failed: " << status << " "
               << start_res.message();
    return status;
  }

  if (!mongodb_helper_->InsertUpdateVersion(req.workstation_id(), version,
                                            container_name, create_req.image(),
                                            previous_version)) {
    LOG(ERROR) << "Image updated but failed to save update record: "
               << req.workstation_id();
    res.set_message("镜像已更新，但保存更新记录失败");
    return crow::status::INTERNAL_SERVER_ERROR;
  }

  return crow::status::OK;
}

crow::status Server::QueryUpdateVersionsHandler(
    const AuthContext &auth, const QueryUpdateVersionRequest &req,
    QueryUpdateVersionResponse &res) {
  QueryUpdateVersionRequest scoped = req;
  if (!auth.IsAdmin()) {
    if (!req.workstation_id().empty() &&
        !EnsureWorkstationAccess(auth, req.workstation_id())) {
      return crow::status::FORBIDDEN;
    }
    if (req.workstation_id().empty() && auth.site_id.has_value()) {
      scoped.set_site_id(*auth.site_id);
    }
  }

  constexpr uint32_t kMaxPageSize = 100;
  if (scoped.page_size() == 0 || scoped.page_size() > kMaxPageSize) {
    return crow::status::BAD_REQUEST;
  }
  if ((scoped.start_time() > 0) != (scoped.end_time() > 0)) {
    return crow::status::BAD_REQUEST;
  }
  if (scoped.start_time() > 0 && scoped.end_time() > 0 &&
      scoped.start_time() > scoped.end_time()) {
    return crow::status::BAD_REQUEST;
  }
  if (!mongodb_helper_->ListUpdateVersions(scoped, res)) {
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  return crow::status::OK;
}

std::string Server::MakeDockerAuthJson() {
  using bsoncxx::builder::basic::kvp;
  const auto doc = bsoncxx::builder::basic::make_document(
      kvp("username", absl::GetFlag(FLAGS_necessi_jihu_username)),
      kvp("password", absl::GetFlag(FLAGS_necessi_jihu_password)),
      kvp("serveraddress", kNecessiJihuRegistry.data()));
  return bsoncxx::to_json(doc);
}

namespace {
size_t ImageVersionWriteFunction(void *contents, size_t size, size_t nmemb,
                                 void *userp) {
  static_cast<std::string *>(userp)->append(static_cast<char *>(contents),
                                            size * nmemb);
  return size * nmemb;
}

bool IsStringMatchVersionPattern(std::string_view ver) {
  if (ver.empty()) {
    return false;
  }
  char last{};
  for (const auto chr : ver) {
    if (chr == '.') {
      if (last == '.') {
        return false;
      }
    } else if (chr < '0' || chr > '9') {
      return false;
    }
    last = chr;
  }
  return ver.front() != '.' && ver.back() != '.';
}
}  // namespace

crow::status Server::RequestRemoteVersion(
    const GetNecessiVersionListRequest & /*req*/,
    GetNecessiVersionListResponse &res) {
  // 请求token

  UniquePtrCurl const curl{curl_easy_init()};
  if (!curl) {
    LOG(ERROR) << "curl_easy_init failed";
    return crow::status::INTERNAL_SERVER_ERROR;
  }

  const auto username = absl::GetFlag(FLAGS_necessi_jihu_username);
  const auto password = absl::GetFlag(FLAGS_necessi_jihu_password);
  if (username.empty() || password.empty()) {
    LOG(ERROR) << "JihuLab username and password are not set";
    return crow::status::INTERNAL_SERVER_ERROR;
  }

  std::string response;

  curl_easy_setopt(curl.get(), CURLOPT_URL, kUrlJihuAuth.data());
  curl_easy_setopt(curl.get(), CURLOPT_USERNAME, username.data());
  curl_easy_setopt(curl.get(), CURLOPT_PASSWORD, password.data());
  curl_easy_setopt(curl.get(), CURLOPT_WRITEFUNCTION,
                   ImageVersionWriteFunction);
  curl_easy_setopt(curl.get(), CURLOPT_WRITEDATA, &response);
  curl_easy_setopt(curl.get(), CURLOPT_TIMEOUT, kHttpTimeoutSeconds);

  CURLcode ret = curl_easy_perform(curl.get());
  if (ret != CURLE_OK) {
    LOG(ERROR) << "Request failed: " << kUrlJihuAuth
               << ", CURL error: " << curl_easy_strerror(ret);
    return crow::status::INTERNAL_SERVER_ERROR;
  }

  std::string auth{"Authorization: Bearer "};
  try {
    const bsoncxx::document::value doc = bsoncxx::from_json(response);
    auth.append(doc["token"].get_string().value);
  } catch (const std::exception &e) {
    LOG(ERROR) << "Exception: " << e.what();
    return crow::status::INTERNAL_SERVER_ERROR;
  }

  // 携带token请求列表

  curl_easy_reset(curl.get());
  response.clear();
  curl_easy_setopt(curl.get(), CURLOPT_URL, kUrlJihuTagList.data());
  curl_easy_setopt(curl.get(), CURLOPT_WRITEFUNCTION,
                   ImageVersionWriteFunction);
  curl_easy_setopt(curl.get(), CURLOPT_WRITEDATA, &response);
  curl_easy_setopt(curl.get(), CURLOPT_TIMEOUT, kHttpTimeoutSeconds);
  curl_slist *const headers = curl_slist_append(nullptr, auth.c_str());
  curl_easy_setopt(curl.get(), CURLOPT_HTTPHEADER, headers);
  ret = curl_easy_perform(curl.get());
  curl_slist_free_all(headers);
  if (ret != CURLE_OK) {
    LOG(ERROR) << "Request failed: " << kUrlJihuTagList
               << ", CURL error: " << curl_easy_strerror(ret);
    return crow::status::INTERNAL_SERVER_ERROR;
  }

  try {
    const bsoncxx::document::value doc = bsoncxx::from_json(response);
    for (const auto &tag : doc["tags"].get_array().value) {
      const auto tag_str = tag.get_string().value;
      if (IsStringMatchVersionPattern(tag_str)) {
        auto *const ver = res.add_list();
        ver->set_is_local(false);
        ver->set_version(tag_str);
      }
    }
  } catch (const std::exception &e) {
    LOG(ERROR) << "Exception: " << e.what();
    res.clear_list();
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  return crow::status::OK;
}

crow::status Server::ListNecessiVersionHandler(
    const AuthContext &auth, const GetNecessiVersionListRequest &req,
    GetNecessiVersionListResponse &res) {
  if (!EnsureWorkstationAccess(auth, req.workstation_id())) {
    return crow::status::FORBIDDEN;
  }

  auto ret = RequestRemoteVersion(req, res);
  bool remote_failed = false;
  if (ret != crow::status::OK) {
    LOG(ERROR) << "RequestRemoteVersion failed";
    res.set_message("获取远程镜像列表失败");
    remote_failed = true;
  }

  const auto connection = tunnel_registry_->GetByVip(req.vip());
  if (!connection) {
    return crow::status::NOT_FOUND;
  }
  ListDockerImageRequest request;
  request.set_prefix_filter(kNecessiJihuPrefix);
  const auto result = connection->ListImage(request);
  if (result) {
    for (const auto &ver_str : result->tag()) {
      if (ver_str.size() <= kNecessiJihuPrefix.size() + 1) {
        continue;
      }
      const std::string_view view{ver_str};
      const auto tag = view.substr(kNecessiJihuPrefix.size() + 1);
      if (IsStringMatchVersionPattern(tag)) {
        auto *const ver = res.add_list();
        ver->set_is_local(true);
        ver->set_version(tag);
      }
    }
  } else {
    if (remote_failed) {
      return crow::status::INTERNAL_SERVER_ERROR;
    }
  }

  return crow::status::OK;
}

crow::status Server::PullNecessiVersionHandler(
    const AuthContext &auth, const PullNecessiVersionRequest &req,
    PullNecessiVersionResponse &res) {
  if (!EnsureWorkstationAccess(auth, req.workstation_id())) {
    return crow::status::FORBIDDEN;
  }

  const auto connection = tunnel_registry_->GetByVip(req.vip());
  if (!connection) {
    res.set_message("agent未连接");
    return crow::status::NOT_FOUND;
  }
  CreateDockerImageRequest request;
  request.set_image(kNecessiJihuPrefix);
  request.set_tag(req.version());
  request.set_auth(MakeDockerAuthJson());
  const auto result = connection->CreateImage(
      request, std::chrono::seconds(kGrpcPullImageTimeoutSeconds));
  if (!result) {
    res.set_message("agent无响应");
    LOG(ERROR) << "Pull necessi image failed: agent not responding";
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  if (result->code() != crow::status::OK) {
    res.set_message("拉取镜像失败");
    LOG(ERROR) << "Pull necessi image failed, agent returned code: "
               << result->code();
    return static_cast<crow::status>(result->code());
  }

  return crow::status::OK;
}

crow::status Server::QueryProductionReportsHandler(
    const AuthContext &auth, const QueryProductionReportsRequest &req,
    ProductionReportsResponse &res) {
  if (!EnsureWorkstationAccess(auth, req.workstation_id())) {
    return crow::status::FORBIDDEN;
  }
  if (!mongodb_helper_->GetProductionHourlyReports(req, res)) {
    return crow::status::BAD_REQUEST;
  }
  return crow::status::OK;
}

crow::status Server::QueryProductionPeakHandler(
    const AuthContext &auth, const QueryProductionPeakRequest &req,
    ProductionPeakResponse &res) {
  if (!EnsureWorkstationAccess(auth, req.workstation_id())) {
    return crow::status::FORBIDDEN;
  }
  if (!mongodb_helper_->GetProductionPeakReports(req, res)) {
    return crow::status::BAD_REQUEST;
  }
  return crow::status::OK;
}

void Server::RegisterWorkstationAPI() {
  CROW_ROUTE((*app_), "/api/workstations")
  ([this](const crow::request &req) {
    return AuthenticatedGetHandler<GetWorkstationResponse>(
        req, [this](const AuthContext &auth, GetWorkstationResponse &response) {
          return ListWorkstationHandler(auth, response);
        });
  });

  CROW_ROUTE((*app_), "/api/workstation")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedPostHandler<CreateWorkstationRequest,
                                        CreateWorkstationResponse>(
            req, true,
            [this](const AuthContext &auth,
                   const CreateWorkstationRequest &request,
                   CreateWorkstationResponse &response) {
              return CreateWorkstationHandler(auth, request, response);
            });
      });

  CROW_ROUTE((*app_), "/api/workstation/delete")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedPostHandler<DeleteWorkstationRequest,
                                        DeleteWorkstationResponse>(
            req, true,
            [this](const AuthContext &auth,
                   const DeleteWorkstationRequest &request,
                   DeleteWorkstationResponse &response) {
              return DeleteWorkstationHandler(auth, request, response);
            });
      });

  CROW_ROUTE((*app_), "/api/necessi/deploy")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedPostHandler<UpdateNecessiRequest,
                                        UpdateNecessiResponse>(
            req, true,
            [this](const AuthContext &auth, const UpdateNecessiRequest &request,
                   UpdateNecessiResponse &response) {
              return UpdateNecessiHandler(auth, request, response);
            });
      });

  CROW_ROUTE((*app_), "/api/necessi/version")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedPostHandler<GetNecessiVersionListRequest,
                                        GetNecessiVersionListResponse>(
            req, false,
            [this](const AuthContext &auth,
                   const GetNecessiVersionListRequest &request,
                   GetNecessiVersionListResponse &response) {
              return ListNecessiVersionHandler(auth, request, response);
            });
      });

  CROW_ROUTE((*app_), "/api/necessi/pull")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedPostHandler<PullNecessiVersionRequest,
                                        PullNecessiVersionResponse>(
            req, true,
            [this](const AuthContext &auth,
                   const PullNecessiVersionRequest &request,
                   PullNecessiVersionResponse &response) {
              return PullNecessiVersionHandler(auth, request, response);
            });
      });

  CROW_ROUTE((*app_), "/api/necessi/update-versions")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedPostHandler<QueryUpdateVersionRequest,
                                        QueryUpdateVersionResponse>(
            req, false,
            [this](const AuthContext &auth,
                   const QueryUpdateVersionRequest &request,
                   QueryUpdateVersionResponse &response) {
              return QueryUpdateVersionsHandler(auth, request, response);
            });
      });

  CROW_ROUTE((*app_), "/api/workstation/production/reports")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedPostHandler<QueryProductionReportsRequest,
                                        ProductionReportsResponse>(
            req, false,
            [this](const AuthContext &auth,
                   const QueryProductionReportsRequest &request,
                   ProductionReportsResponse &response) {
              return QueryProductionReportsHandler(auth, request, response);
            });
      });
  CROW_ROUTE((*app_), "/api/workstation/production/peak")
      .methods("POST"_method)([this](const crow::request &req) {
        return AuthenticatedPostHandler<QueryProductionPeakRequest,
                                        ProductionPeakResponse>(
            req, false,
            [this](const AuthContext &auth,
                   const QueryProductionPeakRequest &request,
                   ProductionPeakResponse &response) {
              return QueryProductionPeakHandler(auth, request, response);
            });
      });
}
}  // namespace greenseer
