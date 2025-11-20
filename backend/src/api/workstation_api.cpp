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

void ProcessWorkstationParameter(
    std::vector<Parameter> &parameters,
    const std::vector<std::pair<std::string, std::string>> &parameter_format) {
  for (auto &parameter : parameters) {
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
  agent_node_manager_->AddWorkstation(workstation_id, req.serverid());

  // 初始化工作站参数
  std::vector<Parameter> parameters;
  if (!LoadWorkstationParameterConfig(parameters)) {
    LOG(ERROR) << "加载工作站参数配置失败: " << workstation_id;
  }
  ProcessWorkstationParameter(parameters, {{"workstation_id", workstation_id}});
  if (!mongodb_helper_->UpsertWorkstationParameter(workstation_id,
                                                   parameters)) {
    LOG(ERROR) << "初始化工作站参数失败: " << workstation_id;
  }
  return crow::status::CREATED;
}

crow::status Server::DeleteWorkstationHandler(
    const DeleteWorkstationRequest &req, DeleteWorkstationResponse &res) {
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