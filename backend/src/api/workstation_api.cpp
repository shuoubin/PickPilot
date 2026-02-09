#include "absl/log/log.h"
#include "server.hpp"
#include "util/json.hpp"

namespace greenseer {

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
const std::string k_backend_port = "backend_port";
const std::string k_ws_port = "ws_port";
const std::string k_robot_server_port = "robot_semi_control.robot_server_port";
const std::string k_plc_server_port = "robot_semi_control.plc_server_port";
const std::string k_receive_weight_server_port = "receive_weight_server_port";
const std::string k_send_weight_server_port = "send_weight_server_port";

void ProcessWorkstationParameter(
    std::vector<Parameter> &parameters,
    const std::vector<std::pair<std::string, std::string>> &parameter_format,
    const CreateWorkstationRequest &req) {
  for (auto &parameter : parameters) {
    if (parameter.node_name == k_watchdog_node) {
      if (parameter.param_key == k_backend_port) {
        parameter.param_value = std::to_string(req.watchdog_port());
        continue;
      }
    } else if (parameter.node_name == k_visualization_node) {
      if (parameter.param_key == k_ws_port) {
        parameter.param_value = std::to_string(req.visualization_port());
        continue;
      }
    } else if (parameter.node_name == k_control_node) {
      if (parameter.param_key == k_plc_server_port) {
        parameter.param_value = std::to_string(req.control_plc_server_port());
        continue;
      }
      if (parameter.param_key == k_robot_server_port) {
        parameter.param_value = std::to_string(req.control_robot_server_port());
        continue;
      }
      if (parameter.param_key == k_receive_weight_server_port) {
        parameter.param_value =
            std::to_string(req.receive_weight_server_port());
        continue;
      }
      if (parameter.param_key == k_send_weight_server_port) {
        parameter.param_value = std::to_string(req.send_weight_server_port());
        continue;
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
  if (!LoadWorkstationParameterConfig(parameters)) {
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
}
}  // namespace greenseer