#include <array>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <string_view>

#include "absl/log/log.h"
#include "google/protobuf/empty.pb.h"
#include "google/protobuf/util/json_util.h"
#include "grab_data_detail.pb.h"
#include "server.hpp"
#include "util/json.hpp"

namespace greenseer {

namespace {

constexpr std::string_view kConfigMutableFile =
    "configs/workstation-parameter-mutable.json";
constexpr std::string_view kConfigImmutableFile =
    "configs/workstation-parameter-immutable.json";
constexpr std::string_view kWatchdogNode = "watchdog_node";
constexpr std::string_view kNecessiHostPathEnvKey = "NECESSI_HOST_PATH";
constexpr std::string_view kNecessiContainerPathEnvKey =
    "NECESSI_CONTAINER_PATH";
constexpr std::string_view kDefaultHostPath = "/data/necessi";
constexpr std::string_view kDefaultContainerPath = "/workspaces/necessi";
constexpr std::string_view kNecessiImagePrefix = "yincheng/necessi/release";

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

std::string GetEnvWithDefault(const char *key, std::string_view default_value) {
  const char *env_ptr = std::getenv(key);
  if (env_ptr != nullptr) {
    return std::string(env_ptr);
  }
  return std::string(default_value);
}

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
  create_req.set_image(std::string(kNecessiImagePrefix) + ":" + version);
  create_req.set_workstation_id(req.workstation_id());
  create_req.set_network(NETWORK_MODE_HOST);
  create_req.set_gpus("all");

  // Volumes
  const std::string host_base =
      GetEnvWithDefault(kNecessiHostPathEnvKey.data(), kDefaultHostPath);
  const std::string container_base = GetEnvWithDefault(
      kNecessiContainerPathEnvKey.data(), kDefaultContainerPath);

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
  if (status != crow::status::OK) {
    res.set_message(start_res.message());
    LOG(ERROR) << "启动 necessi 容器失败: " << start_res.message();
    return status;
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
