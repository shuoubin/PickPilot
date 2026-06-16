#include <array>
#include <cstdint>
#include <ctime>
#include <string_view>

#include "absl/flags/flag.h"
#include "absl/log/log.h"
#include "flags.hpp"
#include "google/protobuf/empty.pb.h"
#include "google/protobuf/util/json_util.h"
#include "grab_data_detail.pb.h"
#include "server.hpp"
#include "util/curl_raii.hpp"
#include "util/json.hpp"

namespace greenseer {

namespace {

constexpr std::string_view kConfigMutableFile =
    "configs/workstation-parameter-mutable.json";
constexpr std::string_view kConfigImmutableFile =
    "configs/workstation-parameter-immutable.json";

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

// Docker API 返回的 Names 常带前导 '/'，与 MongoDB 中存储的裸名不一致。
std::string NormalizeDockerContainerName(const std::string &name) {
  if (!name.empty() && name.front() == '/') {
    return name.substr(1);
  }
  return name;
}

bool ContainerNamesMatch(const std::string &stored_name,
                         const std::string &docker_name) {
  return NormalizeDockerContainerName(stored_name) ==
         NormalizeDockerContainerName(docker_name);
}
constexpr std::string_view kNecessiContainerNamePrefix = "necessi_";

}  // namespace

bool LoadWorkstationParameterConfig(std::vector<Parameter> &parameters) {
  std::vector<Parameter> tmp;
  bool result = true;
  if (!ParseJsonFromFile(kConfigMutableFile, tmp)) {
    LOG(ERROR) << "解析可修改参数配置文件失败: " << kConfigMutableFile;
    result = false;
  }
  parameters.insert(parameters.end(), tmp.begin(), tmp.end());
  if (!ParseJsonFromFile(kConfigImmutableFile, tmp)) {
    LOG(ERROR) << "解析不可修改参数配置文件失败: " << kConfigImmutableFile;
    result = false;
  }
  parameters.insert(parameters.end(), tmp.begin(), tmp.end());
  return result;
}

void ProcessWorkstationParameter(
    std::vector<Parameter> &parameters,
    const std::vector<std::pair<std::string, std::string>> &parameter_format,
    const CreateWorkstationRequest &req) {
  for (auto &parameter : parameters) {
    for (const auto &param : req.params()) {
      if (param.node_name() == parameter.node_name &&
          param.key() == parameter.param_key) {
        parameter.param_value = param.value();
        parameter.param_type = static_cast<ParameterType>(param.type());
        break;
      }
    }
    for (const auto &[key, value] : parameter_format) {
      std::string const key_str = "{" + key + "}";
      size_t pos = 0;
      while ((pos = parameter.param_value.find(key_str, pos)) !=
             std::string::npos) {
        parameter.param_value.replace(pos, key_str.length(), value);
        pos += value.length();
      }
    }
  }
}

crow::status Server::ListWorkstationHandler(GetWorkstationResponse &res) {
  if (!mongodb_helper_->ListWorkstations(res)) {
    return crow::status::BAD_REQUEST;
  }
  for (auto &workstation : *res.mutable_workstations()) {
    if (!workstation.has_container()) {
      continue;
    }
    auto *container = workstation.mutable_container();
    auto agent_stub = GetAgentStubForWorkstation(workstation.id());
    if (!agent_stub) {
      continue;
    }
    auto context = CreateGrpcClientContext();
    ListContainerStateResult state_result;
    auto status = agent_stub->ListContainerState(
        context.get(), google::protobuf::Empty::default_instance(),
        &state_result);
    if (!status.ok()) {
      continue;
    }
    for (const auto &item : state_result.response().containers()) {
      if (ContainerNamesMatch(container->name(), item.name())) {
        if (item.status() != container->status()) {
          container->set_status(item.status());
          if (!mongodb_helper_->UpsertWorkstationContainer(workstation.id(),
                                                           *container)) {
            LOG(WARNING) << "同步工位容器状态失败: " << workstation.id();
          }
        }
        break;
      }
    }
  }
  return crow::status::OK;
}

crow::status Server::CreateWorkstationHandler(
    const CreateWorkstationRequest &req, CreateWorkstationResponse &res) {
  if (req.vip().empty() || req.vport() <= 0) {
    res.set_message("创建工位时必须提供有效的vip和vport");
    return crow::status::BAD_REQUEST;
  }
  if (!mongodb_helper_->CreateWorkstation(req, res)) {
    return crow::status::BAD_REQUEST;
  }
  const std::string &workstation_id = res.id();
  agent_node_manager_->AddWorkstation(
      workstation_id, WorkstationEndpoint{req.vip(), req.vport()});

  // 初始化工作站参数
  std::vector<Parameter> parameters;
  if (req.has_config_json() && !req.config_json().empty()) {
    if (!ParseJsonFromString(req.config_json(), parameters)) {
      LOG(ERROR) << "解析上传的工作站参数配置失败: " << workstation_id;
      LoadWorkstationParameterConfig(parameters);
    }
  } else if (!LoadWorkstationParameterConfig(parameters)) {
    LOG(ERROR) << "加载工作站参数配置失败: " << workstation_id;
  }
  ProcessWorkstationParameter(parameters, {{"workstation_id", workstation_id}},
                              req);
  if (!mongodb_helper_->UpsertWorkstationParameter(workstation_id,
                                                   parameters)) {
    LOG(ERROR) << "初始化工作站参数失败: " << workstation_id;
  }
  return crow::status::CREATED;
}

crow::status Server::DeleteWorkstationHandler(
    const DeleteWorkstationRequest &req, DeleteWorkstationResponse &res) {
  if (mongodb_helper_->CountContainersByWorkstationId(req.id()) > 0) {
    res.set_message("工位下有容器，不允许删除");
    return crow::status::CONFLICT;
  }
  if (!mongodb_helper_->DeleteWorkstation(req, res)) {
    return crow::status::BAD_REQUEST;
  }
  agent_node_manager_->RemoveWorkstation(req.id());
  if (!mongodb_helper_->DeleteWorkstationParameter(req.id())) {
    LOG(ERROR) << "删除工作站参数失败: " << req.id();
  }
  return crow::status::NO_CONTENT;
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
  if (info.has_bottom_scan_pos()) {
    create_req.add_env("BOTTOM_SCAN_POS=" + info.bottom_scan_pos());
  }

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

  const auto agent_client = GetAgentStubForWorkstation(req.workstation_id());
  if (!agent_client) {
    return crow::status::NOT_FOUND;
  }
  auto context = std::make_unique<grpc::ClientContext>();
  context->set_deadline(std::chrono::system_clock::now() +
                        std::chrono::seconds(kGrpcPullImageTimeoutSeconds));
  ListDockerImageRequest request;
  request.set_prefix_filter(kNecessiJihuPrefix);
  ListDockerImageResult result;
  const grpc::Status status =
      agent_client->ListImage(context.get(), request, &result);
  if (!status.ok()) {
    LOG(ERROR) << "获取本地镜像列表失败: " << status.error_code() << " "
               << status.error_message();
    if (remote_failed) {
      res.set_message("获取镜像列表失败");
      return crow::status::INTERNAL_SERVER_ERROR;
    }
    res.set_message("获取本地镜像列表失败");
  }

  for (const auto &ver_str : result.tag()) {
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

  return crow::status::OK;
}

crow::status Server::PullNecessiVersionHandler(
    const PullNecessiVersionRequest &req,
    PullNecessiVersionResponse & /*res*/) {
  const auto agent_client = GetAgentStubForWorkstation(req.workstation_id());
  if (!agent_client) {
    return crow::status::NOT_FOUND;
  }
  auto context = CreateGrpcClientContext();
  CreateDockerImageRequest request;
  request.set_image(kNecessiJihuPrefix);
  request.set_tag(req.version());
  request.set_auth(MakeDockerAuthJson());
  CreateDockerImageResult result;
  const grpc::Status status =
      agent_client->CreateImage(context.get(), request, &result);
  if (!status.ok()) {
    LOG(ERROR) << "拉取镜像失败: " << status.error_code() << " "
               << status.error_message();
    return crow::status::INTERNAL_SERVER_ERROR;
  }
  if (result.code() != crow::status::OK) {
    LOG(ERROR) << "拉取镜像失败, Agent返回: " << result.code();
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
