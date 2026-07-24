#include <array>
#include <cstdint>
#include <ctime>
#include <string_view>
#include <unordered_map>

#include "absl/flags/flag.h"
#include "absl/log/log.h"
#include "flags.hpp"
#include "google/protobuf/util/json_util.h"
#include "grab_data_detail.pb.h"
#include "server.hpp"
#include "util/curl_raii.hpp"

namespace greenseer {

namespace {

constexpr std::string_view kWatchdogNode = "watchdog_node";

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
constexpr std::string_view kNecessiRestartPolicy = "always";

std::string ExtractTagFromImage(std::string_view image) {
  const auto separator = image.rfind(':');
  const auto last_slash = image.rfind('/');
  if (separator == std::string_view::npos ||
      (last_slash != std::string_view::npos && separator < last_slash)) {
    return {};
  }
  return std::string(image.substr(separator + 1));
}

bool ShouldSyncContainerState(const WorkstationInfo &before,
                              const WorkstationInfo &after) {
  if (!after.has_container()) {
    return false;
  }
  if (!before.has_container()) {
    return true;
  }
  return before.container().status() != after.container().status();
}

}  // namespace

crow::status Server::ListWorkstationHandler(GetWorkstationResponse &res) {
  if (!mongodb_helper_->ListWorkstations(res)) {
    return crow::status::INTERNAL_SERVER_ERROR;
  }

  std::unordered_map<std::string, GetWorkstationResponse> by_vip;
  for (auto &workstation : *res.mutable_workstations()) {
    *by_vip[workstation.vip()].add_workstations() = std::move(workstation);
  }
  res.clear_workstations();

  for (auto &[vip, group] : by_vip) {
    const auto connection = tunnel_registry_->GetByVip(vip);
    if (!connection) {
      for (auto &workstation : *group.mutable_workstations()) {
        *res.add_workstations() = std::move(workstation);
      }
      continue;
    }

    SyncWorkstationContainerStatesRequest sync_req;
    for (const auto &workstation : group.workstations()) {
      *sync_req.add_workstations() = workstation;
    }
    const auto result = connection->SyncWorkstationContainerStates(sync_req);
    if (result && result->code() == crow::status::OK) {
      std::unordered_map<std::string, WorkstationInfo> before_by_id;
      for (const auto &workstation : group.workstations()) {
        before_by_id.emplace(workstation.id(), workstation);
      }
      for (const auto &workstation : result->response().workstations()) {
        *res.add_workstations() = workstation;
        const auto before_it = before_by_id.find(workstation.id());
        const WorkstationInfo &before = before_it != before_by_id.end()
                                            ? before_it->second
                                            : WorkstationInfo{};
        if (!ShouldSyncContainerState(before, workstation)) {
          continue;
        }
        if (!mongodb_helper_->UpsertWorkstationContainer(
                workstation.id(), workstation.container())) {
          LOG(WARNING) << "同步工位容器状态到 MongoDB 失败: "
                       << workstation.id();
        }
      }
      continue;
    }

    LOG(WARNING) << "同步工位容器状态失败, vip=" << vip;
    for (auto &workstation : *group.mutable_workstations()) {
      *res.add_workstations() = std::move(workstation);
    }
  }

  return crow::status::OK;
}

crow::status Server::CreateWorkstationHandler(
    const CreateWorkstationRequest &req, CreateWorkstationResponse &res) {
  if (req.vip().empty()) {
    res.set_message("创建工位时必须提供有效的vip");
    return crow::status::BAD_REQUEST;
  }

  const auto connection = tunnel_registry_->GetByVip(req.vip());
  if (!connection) {
    res.set_message("目标 agent 未连接");
    return crow::status::SERVICE_UNAVAILABLE;
  }

  auto result = connection->CreateWorkstation(req);
  if (!result) {
    LOG(ERROR) << "创建工位失败: agent 无响应";
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  res = std::move(*result->mutable_response());
  const auto status = static_cast<crow::status>(result->code());
  if (status == crow::status::CREATED && !res.id().empty()) {
    if (!mongodb_helper_->InsertWorkstation(req, res.id())) {
      LOG(ERROR) << "同步工位记录到 MongoDB 失败: " << res.id();
    }
  }
  return status;
}

crow::status Server::DeleteWorkstationHandler(
    const DeleteWorkstationRequest &req, DeleteWorkstationResponse &res) {
  WorkstationInfo workstation;
  if (!mongodb_helper_->GetWorkstation(req.id(), workstation)) {
    return crow::status::NOT_FOUND;
  }

  const auto connection = tunnel_registry_->GetByWorkstationId(req.id());
  if (!connection) {
    res.set_message("目标 agent 未连接");
    return crow::status::SERVICE_UNAVAILABLE;
  }

  auto result = connection->DeleteWorkstation(req);
  if (!result) {
    LOG(ERROR) << "删除工位失败: agent 无响应";
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  res = std::move(*result->mutable_response());
  const auto status = static_cast<crow::status>(result->code());
  if (status == crow::status::NO_CONTENT) {
    tunnel_registry_->RemoveWorkstationCache(req.id());
    if (!mongodb_helper_->DeleteWorkstation(req)) {
      LOG(ERROR) << "同步删除工位记录失败: " << req.id();
    }
  }
  return status;
}

crow::status Server::UpdateNecessiHandler(const UpdateNecessiRequest &req,
                                          UpdateNecessiResponse &res) {
  WorkstationInfo info;
  if (!mongodb_helper_->GetWorkstation(req.workstation_id(), info)) {
    return crow::status::NOT_FOUND;
  }

  const std::string version = req.version().empty() ? "latest" : req.version();
  const std::string container_name =
      std::string(kNecessiContainerNamePrefix) + info.name() + "_" + version;
  const std::string previous_version =
      info.has_container() ? ExtractTagFromImage(info.container().image()) : "";

  if (info.has_container()) {
    DeleteContainerRequest del_req;
    del_req.set_id(info.container().name());
    del_req.set_workstation_id(req.workstation_id());
    DeleteContainerResponse del_res;
    DeleteContainerHandler(del_req, del_res);
  }

  CreateContainerRequest create_req;
  create_req.set_name(container_name);
  create_req.set_image(std::string(kNecessiJihuPrefix) + ":" + version);
  create_req.set_workstation_id(req.workstation_id());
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
  crow::status status = CreateContainerHandler(create_req, create_res);
  if (status != crow::status::CREATED) {
    res.set_message(create_res.message());
    LOG(ERROR) << "创建 necessi 容器失败: " << create_res.message();
    return status;
  }

  res.set_container_id(create_res.id());

  // Start the container
  StartContainerRequest start_req;
  start_req.set_id(create_res.id());
  start_req.set_workstation_id(req.workstation_id());
  StartContainerResponse start_res;
  status = StartContainerHandler(start_req, start_res);
  if (status != crow::status::OK && status != crow::status::NO_CONTENT) {
    res.set_message(start_res.message());
    LOG(ERROR) << "启动necessi容器失败: " << status << " "
               << start_res.message();
    return status;
  }

  if (!mongodb_helper_->InsertUpdateVersion(req.workstation_id(), version,
                                            container_name, create_req.image(),
                                            previous_version)) {
    LOG(ERROR) << "镜像已更新，但保存更新记录失败: " << req.workstation_id();
    res.set_message("镜像已更新，但保存更新记录失败");
    return crow::status::INTERNAL_SERVER_ERROR;
  }

  return crow::status::OK;
}

crow::status Server::QueryUpdateVersionsHandler(
    const QueryUpdateVersionRequest &req, QueryUpdateVersionResponse &res) {
  constexpr uint32_t kMaxPageSize = 100;
  if (req.page_size() == 0 || req.page_size() > kMaxPageSize) {
    return crow::status::BAD_REQUEST;
  }
  if ((req.start_time() > 0) != (req.end_time() > 0)) {
    return crow::status::BAD_REQUEST;
  }
  if (req.start_time() > 0 && req.end_time() > 0 &&
      req.start_time() > req.end_time()) {
    return crow::status::BAD_REQUEST;
  }
  if (!mongodb_helper_->ListUpdateVersions(req, res)) {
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
    LOG(ERROR) << "curl_easy_init 失败";
    return crow::status::INTERNAL_SERVER_ERROR;
  }

  const auto username = absl::GetFlag(FLAGS_necessi_jihu_username);
  const auto password = absl::GetFlag(FLAGS_necessi_jihu_password);
  if (username.empty() || password.empty()) {
    LOG(ERROR) << "未设置极狐用户名和密码";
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
    LOG(ERROR) << "请求" << kUrlJihuAuth
               << "失败， CURL返回: " << curl_easy_strerror(ret);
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
    LOG(ERROR) << "请求" << kUrlJihuTagList
               << "失败， CURL返回: " << curl_easy_strerror(ret);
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
    const GetNecessiVersionListRequest &req,
    GetNecessiVersionListResponse &res) {
  auto ret = RequestRemoteVersion(req, res);
  bool remote_failed = false;
  if (ret != crow::status::OK) {
    LOG(ERROR) << "RequestRemoteVersion failed";
    res.set_message("获取远程镜像列表失败");
    remote_failed = true;
  }

  const auto connection =
      tunnel_registry_->GetByWorkstationId(req.workstation_id());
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
    const PullNecessiVersionRequest &req,
    PullNecessiVersionResponse & /*res*/) {
  const auto connection =
      tunnel_registry_->GetByWorkstationId(req.workstation_id());
  if (!connection) {
    return crow::status::NOT_FOUND;
  }
  CreateDockerImageRequest request;
  request.set_image(kNecessiJihuPrefix);
  request.set_tag(req.version());
  request.set_auth(MakeDockerAuthJson());
  const auto result = connection->CreateImage(
      request, std::chrono::seconds(kGrpcPullImageTimeoutSeconds));
  if (!result) {
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  if (result->code() != crow::status::OK) {
    LOG(ERROR) << "拉取镜像失败, Agent返回: " << result->code();
    return crow::status::INTERNAL_SERVER_ERROR;
  }

  return crow::status::OK;
}

crow::status Server::QueryProductionReportsHandler(
    const QueryProductionReportsRequest &req, ProductionReportsResponse &res) {
  if (!mongodb_helper_->GetProductionHourlyReports(req, res)) {
    return crow::status::BAD_REQUEST;
  }
  return crow::status::OK;
}

crow::status Server::QueryProductionPeakHandler(
    const QueryProductionPeakRequest &req, ProductionPeakResponse &res) {
  if (!mongodb_helper_->GetProductionPeakReports(req, res)) {
    return crow::status::BAD_REQUEST;
  }
  return crow::status::OK;
}

void Server::RegisterWorkstationAPI() {
  CROW_ROUTE((*app_), "/api/workstations")
  ([this] {
    return GetHandler<GetWorkstationResponse>(
        [this](GetWorkstationResponse &res) {
          return ListWorkstationHandler(res);
        });
  });

  CROW_ROUTE((*app_), "/api/workstation")
      .methods("POST"_method)([this](const crow::request &req) {
        return PostHandler<CreateWorkstationRequest, CreateWorkstationResponse>(
            req, [this](const CreateWorkstationRequest &req,
                        CreateWorkstationResponse &res) {
              return CreateWorkstationHandler(req, res);
            });
      });

  CROW_ROUTE((*app_), "/api/workstation/delete")
      .methods("POST"_method)([this](const crow::request &req) {
        return PostHandler<DeleteWorkstationRequest, DeleteWorkstationResponse>(
            req, [this](const DeleteWorkstationRequest &req,
                        DeleteWorkstationResponse &res) {
              return DeleteWorkstationHandler(req, res);
            });
      });

  CROW_ROUTE((*app_), "/api/necessi/deploy")
      .methods("POST"_method)([this](const crow::request &req) {
        return PostHandler<UpdateNecessiRequest, UpdateNecessiResponse>(
            req, [this](const UpdateNecessiRequest &req,
                        UpdateNecessiResponse &res) {
              return UpdateNecessiHandler(req, res);
            });
      });

  // 镜像版本列表
  CROW_ROUTE((*app_), "/api/necessi/version")
      .methods("POST"_method)([this](const crow::request &req) {
        return PostHandler<GetNecessiVersionListRequest,
                           GetNecessiVersionListResponse>(
            req, [this](const GetNecessiVersionListRequest &req,
                        GetNecessiVersionListResponse &res) {
              return ListNecessiVersionHandler(req, res);
            });
      });

  // 拉取镜像
  CROW_ROUTE((*app_), "/api/necessi/pull")
      .methods("POST"_method)([this](const crow::request &req) {
        return PostHandler<PullNecessiVersionRequest,
                           PullNecessiVersionResponse>(
            req, [this](const PullNecessiVersionRequest &req,
                        PullNecessiVersionResponse &res) {
              return PullNecessiVersionHandler(req, res);
            });
      });

  CROW_ROUTE((*app_), "/api/necessi/update-versions")
      .methods("POST"_method)([this](const crow::request &req) {
        return PostHandler<QueryUpdateVersionRequest,
                           QueryUpdateVersionResponse>(
            req, [this](const QueryUpdateVersionRequest &req,
                        QueryUpdateVersionResponse &res) {
              return QueryUpdateVersionsHandler(req, res);
            });
      });

  // 生产数据查询
  CROW_ROUTE((*app_), "/api/workstation/production/reports")
      .methods("POST"_method)([this](const crow::request &req) {
        return PostHandler<QueryProductionReportsRequest,
                           ProductionReportsResponse>(
            req, [this](const QueryProductionReportsRequest &req,
                        ProductionReportsResponse &res) {
              return QueryProductionReportsHandler(req, res);
            });
      });
  CROW_ROUTE((*app_), "/api/workstation/production/peak")
      .methods("POST"_method)([this](const crow::request &req) {
        return PostHandler<QueryProductionPeakRequest, ProductionPeakResponse>(
            req, [this](const QueryProductionPeakRequest &req,
                        ProductionPeakResponse &res) {
              return QueryProductionPeakHandler(req, res);
            });
      });
}
}  // namespace greenseer
