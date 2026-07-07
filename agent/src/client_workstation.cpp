#include "absl/log/log.h"
#include "bsoncxx/array/view.hpp"
#include "bsoncxx/document/view.hpp"
#include "bsoncxx/json.hpp"
#include "bsoncxx/types.hpp"
#include "tunnel_client.hpp"

namespace greenseer {

namespace {

constexpr std::string_view kConfigMutableFile =
    "configs/workstation-parameter-mutable.json";
constexpr std::string_view kConfigImmutableFile =
    "configs/workstation-parameter-immutable.json";

const std::string kKeyParams = "params";

const std::string kKeyNodeName = "node_name";
const std::string kKeyParamKey = "param_key";
const std::string kKeyParamType = "param_type";
const std::string kKeyParamValue = "param_value";
const std::string kKeyCanModify = "can_modify";
const std::string kKeyDescription = "description";

// Docker API返回的Names常带前导'/'，与MongoDB中存储的裸名不一致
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

bool ParseJsonFromString(const std::string &json_str,
                         std::vector<Parameter> &parameters) {
  try {
    // 使用 bsoncxx 解析 JSON 字符串
    const bsoncxx::document::value doc = bsoncxx::from_json(json_str);
    const bsoncxx::document::view doc_view = doc.view();

    // 获取 params 数组
    auto params_element = doc_view[kKeyParams];
    if (params_element.type() != bsoncxx::type::k_array) {
      LOG(ERROR) << "params is not an array";
      return false;
    }

    const bsoncxx::array::view params_array = params_element.get_array();
    parameters.clear();

    // 遍历数组中的每个参数对象
    for (const auto &param_doc : params_array) {
      if (param_doc.type() != bsoncxx::type::k_document) {
        LOG(WARNING) << "Skipping non-document element in params array";
        continue;
      }

      const bsoncxx::document::view param_view = param_doc.get_document();
      const std::string node_name{param_view[kKeyNodeName].get_string().value};
      const std::string param_key{param_view[kKeyParamKey].get_string().value};
      const std::string param_value{
          param_view[kKeyParamValue].get_string().value};
      const std::string description{
          param_view[kKeyDescription].get_string().value};

      const int param_type_int = param_view[kKeyParamType].get_int32().value;
      const bool can_modify = param_view[kKeyCanModify].get_bool().value;

      parameters.emplace_back(Parameter{
          node_name, param_key, static_cast<ParameterType>(param_type_int),
          param_value, can_modify, description});
    }

    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "ParseJsonFromString failed: " << e.what();
    return false;
  }
}

bool ParseJsonFromFile(std::string_view file_path,
                       std::vector<Parameter> &parameters) {
  std::ifstream file{std::string(file_path)};
  if (!file.is_open()) {
    LOG(ERROR) << "无法打开文件: " << file_path;
    return false;
  }
  std::stringstream buffer;
  buffer << file.rdbuf();
  file.close();
  return ParseJsonFromString(buffer.str(), parameters);
}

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

}  // namespace

void TunnelClient::SyncWorkstationContainerStates(ServerMessage &msg) {
  ClientMessage reply;
  reply.set_id(msg.id());

  const auto &req = msg.sync_workstation_container_states();
  auto &res = *reply.mutable_sync_workstation_container_states();
  auto &api_res = *res.mutable_response();

  ListContainerStateResult states;
  DockerClient::GetInstance().ListContainerState(states);

  for (const auto &input_workstation : req.workstations()) {
    auto workstation = input_workstation;
    if (workstation.has_container()) {
      auto &container = *workstation.mutable_container();
      for (const auto &item : states.response().containers()) {
        if (ContainerNamesMatch(container.name(), item.name())) {
          if (item.status() != container.status()) {
            container.set_status(item.status());
            if (!mongodb_helper_->UpsertWorkstationContainer(workstation.id(),
                                                             container)) {
              LOG(WARNING) << "同步工位容器状态失败: " << workstation.id();
            }
          }
          break;
        }
      }
    }
    *api_res.add_workstations() = std::move(workstation);
  }

  res.set_code(crow::status::OK);
  Send(reply);
}

void TunnelClient::CreateWorkstation(ServerMessage &msg) {
  ClientMessage reply;
  reply.set_id(msg.id());

  auto &req = *msg.mutable_create_workstation();
  auto &res = *reply.mutable_create_workstation();
  auto &api_res = *res.mutable_response();

  if (!mongodb_helper_->CreateWorkstation(req, api_res)) {
    res.set_code(crow::status::BAD_REQUEST);
    Send(reply);
    return;
  }
  const std::string &workstation_id = api_res.id();

  // 初始化工位参数
  std::vector<Parameter> parameters;
  if (req.has_config_json() && !req.config_json().empty()) {
    if (!ParseJsonFromString(req.config_json(), parameters)) {
      LOG(ERROR) << "解析上传的工位参数配置失败: " << workstation_id;
      LoadWorkstationParameterConfig(parameters);
    }
  } else if (!LoadWorkstationParameterConfig(parameters)) {
    LOG(ERROR) << "加载工位参数配置失败: " << workstation_id;
  }
  ProcessWorkstationParameter(parameters, {{"workstation_id", workstation_id}},
                              req);
  if (!mongodb_helper_->UpsertWorkstationParameter(workstation_id,
                                                   parameters)) {
    LOG(ERROR) << "初始化工位参数失败: " << workstation_id;
  }

  res.set_code(crow::status::CREATED);
  Send(reply);
}

void TunnelClient::DeleteWorkstation(ServerMessage &msg) {
  ClientMessage reply;
  reply.set_id(msg.id());

  auto &req = *msg.mutable_delete_workstation();
  auto &res = *reply.mutable_delete_workstation();
  auto &api_res = *res.mutable_response();

  if (mongodb_helper_->CountContainersByWorkstationId(req.id()) > 0) {
    res.set_code(crow::status::CONFLICT);
    api_res.set_message("工位下有容器，不允许删除");
    Send(reply);
    return;
  }
  if (!mongodb_helper_->DeleteWorkstation(req, api_res)) {
    res.set_code(crow::status::BAD_REQUEST);
    api_res.set_message("MongoDB删除失败");
    Send(reply);
    return;
  }
  if (!mongodb_helper_->DeleteWorkstationParameter(req.id())) {
    LOG(ERROR) << "删除工位参数失败: " << req.id();
  }
  res.set_code(crow::status::NO_CONTENT);
  Send(reply);
}
}  // namespace greenseer