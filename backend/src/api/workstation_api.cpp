#include <cstdlib>

#include "absl/log/log.h"
#include "server.hpp"
#include "util/json.hpp"

namespace greenseer {

namespace {
std::string GetEnvWithDefault(const char *key,
                              const std::string &default_value) {
  const char *env_ptr = std::getenv(key);
  if (env_ptr != nullptr) {
    return std::string(env_ptr);
  }
  return default_value;
}
}  // namespace

const std::string k_config_mutable_file =
    "configs/workstation-parameter-mutable.json";
const std::string k_config_immutable_file =
    "configs/workstation-parameter-immutable.json";

bool LoadWorkstationParameterConfig(std::vector<Parameter> &parameters) {
  std::vector<Parameter> tmp;
  bool result = true;
  if (!ParseJsonFromFile(k_config_mutable_file, tmp)) {
    LOG(ERROR) << "解析可修改参数配置文件失败: " << k_config_mutable_file;
    result = false;
  }
  parameters.insert(parameters.end(), tmp.begin(), tmp.end());
  if (!ParseJsonFromFile(k_config_immutable_file, tmp)) {
    LOG(ERROR) << "解析不可修改参数配置文件失败: " << k_config_immutable_file;
    result = false;
  }
  parameters.insert(parameters.end(), tmp.begin(), tmp.end());
  return result;
}

const std::string k_watchdog_node = "watchdog_node";
const std::string k_visualization_node = "visualization_node";
const std::string k_control_node = "control_node";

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
  return crow::status::OK;
}

crow::status Server::CreateWorkstationHandler(
    const CreateWorkstationRequest &req, CreateWorkstationResponse &res) {
  if (!mongodb_helper_->CreateWorkstation(req, res)) {
    return crow::status::BAD_REQUEST;
  }
  const std::string &workstation_id = res.id();
  agent_node_manager_->AddWorkstation(workstation_id, req.server_id());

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

const std::string k_necessi_host_path = "NECESSI_HOST_PATH";
const std::string k_necessi_container_path = "NECESSI_CONTAINER_PATH";
const std::string k_default_host_path = "/data/necessi";
const std::string k_default_container_path = "/workspaces/necessi";
const std::string k_necessi_image_prefix = "yincheng/necessi/release";
const std::string k_necessi_container_name_prefix = "necessi_";

crow::status Server::UpdateNecessiHandler(const UpdateNecessiRequest &req,
                                          UpdateNecessiResponse &res) {
  WorkstationInfo info;
  if (!mongodb_helper_->GetWorkstation(req.workstation_id(), info)) {
    return crow::status::NOT_FOUND;
  }

  const std::string version = req.version().empty() ? "latest" : req.version();
  const std::string container_name =
      k_necessi_container_name_prefix + info.name() + "_" + version;

  // 首先尝试删除同名的容器，以防冲突
  GetContainerResponse containers;
  if (mongodb_helper_->ListContainers(containers)) {
    for (const auto &container : containers.containers()) {
      if (container.name() == container_name &&
          container.workstation_id() == req.workstation_id()) {
        DeleteContainerRequest del_req;
        del_req.set_id(container.id());
        del_req.set_workstation_id(req.workstation_id());
        DeleteContainerResponse del_res;
        DeleteContainerHandler(del_req, del_res);
      }
    }
  }

  CreateContainerRequest create_req;
  create_req.set_name(container_name);
  create_req.set_image(k_necessi_image_prefix + ":" + version);
  create_req.set_workstation_id(req.workstation_id());
  create_req.set_network(NETWORK_MODE_HOST);
  create_req.set_gpus("all");

  // Volumes
  const std::string host_base =
      GetEnvWithDefault(k_necessi_host_path.c_str(), k_default_host_path);
  const std::string container_base = GetEnvWithDefault(
      k_necessi_container_path.c_str(), k_default_container_path);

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
  if (status != crow::status::OK) {
    res.set_message(start_res.message());
    LOG(ERROR) << "启动 necessi 容器失败: " << start_res.message();
    return status;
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

  CROW_ROUTE((*app_), "/api/workstation/update")
      .methods("POST"_method)([this](const crow::request &req) {
        return PostHandler<UpdateNecessiRequest, UpdateNecessiResponse>(
            req, [this](const UpdateNecessiRequest &req,
                        UpdateNecessiResponse &res) {
              return UpdateNecessiHandler(req, res);
            });
      });
}
}  // namespace greenseer