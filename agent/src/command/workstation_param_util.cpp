#include "workstation_param_util.hpp"

#include <absl/log/log.h>

#include <exception>
#include <fstream>
#include <sstream>
#include <string_view>
#include <utility>
#include <vector>

#include "bsoncxx/array/view-fwd.hpp"
#include "bsoncxx/document/value-fwd.hpp"
#include "bsoncxx/document/view-fwd.hpp"
#include "bsoncxx/json.hpp"
#include "bsoncxx/types-fwd.hpp"
#include "db/workstation_dao.hpp"
#include "workstation_mqtt.pb.h"

namespace greenseer {

namespace {

constexpr std::string_view kConfigMutableFile =
    "configs/workstation-parameter-mutable.json";
constexpr std::string_view kConfigImmutableFile =
    "configs/workstation-parameter-immutable.json";

constexpr std::string_view kKeyParams = "params";
constexpr std::string_view kKeyNodeName = "node_name";
constexpr std::string_view kKeyParamKey = "param_key";
constexpr std::string_view kKeyParamType = "param_type";
constexpr std::string_view kKeyParamValue = "param_value";
constexpr std::string_view kKeyCanModify = "can_modify";
constexpr std::string_view kKeyDescription = "description";

// 单个参数文档 → WorkstationParameter；node_name/param_key 缺失返回 false，
// 其余字段缺失用默认值
bool ParseParameterDocument(const bsoncxx::document::view &view,
                            WorkstationParameter &param) {
  auto iter = view.find(kKeyNodeName);
  if (iter == view.end() || iter->type() != bsoncxx::type::k_string) {
    return false;
  }
  param.node_name = std::string(iter->get_string().value);

  iter = view.find(kKeyParamKey);
  if (iter == view.end() || iter->type() != bsoncxx::type::k_string) {
    return false;
  }
  param.param_key = std::string(iter->get_string().value);

  iter = view.find(kKeyParamValue);
  if (iter != view.end() && iter->type() == bsoncxx::type::k_string) {
    param.param_value = std::string(iter->get_string().value);
  }
  iter = view.find(kKeyParamType);
  if (iter != view.end() && iter->type() == bsoncxx::type::k_int32) {
    param.param_type = iter->get_int32().value;
  }
  iter = view.find(kKeyCanModify);
  if (iter != view.end() && iter->type() == bsoncxx::type::k_bool) {
    param.can_modify = iter->get_bool().value;
  }
  iter = view.find(kKeyDescription);
  if (iter != view.end() && iter->type() == bsoncxx::type::k_string) {
    param.description = std::string(iter->get_string().value);
  }
  return true;
}

}  // namespace

bool ParseWorkstationParametersFromJson(
    const std::string &json, std::vector<WorkstationParameter> &parameters) {
  try {
    const bsoncxx::document::value doc = bsoncxx::from_json(json);
    const bsoncxx::document::view doc_view = doc.view();

    const auto params_element = doc_view[kKeyParams];
    if (params_element.type() != bsoncxx::type::k_array) {
      LOG(ERROR) << "params is not an array";
      return false;
    }

    const bsoncxx::array::view params_array = params_element.get_array();
    parameters.clear();

    for (const auto &param_element : params_array) {
      if (param_element.type() != bsoncxx::type::k_document) {
        LOG(WARNING) << "Skipping non-document element in params array";
        continue;
      }
      WorkstationParameter param;
      if (ParseParameterDocument(param_element.get_document().view(), param)) {
        parameters.push_back(std::move(param));
      } else {
        LOG(WARNING) << "Skipping param without node_name/param_key";
      }
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "ParseWorkstationParametersFromJson failed: " << e.what();
    return false;
  }
}

bool ParseWorkstationParametersFromFile(
    std::string_view file_path, std::vector<WorkstationParameter> &parameters) {
  std::ifstream file{std::string(file_path)};
  if (!file.is_open()) {
    LOG(ERROR) << "Failed to open file: " << file_path;
    return false;
  }
  std::stringstream buffer;
  buffer << file.rdbuf();
  file.close();
  return ParseWorkstationParametersFromJson(buffer.str(), parameters);
}

bool LoadDefaultWorkstationParameters(
    std::vector<WorkstationParameter> &parameters) {
  std::vector<WorkstationParameter> tmp;
  bool result = true;
  if (!ParseWorkstationParametersFromFile(kConfigMutableFile, tmp)) {
    LOG(ERROR) << "ParseWorkstationParametersFromFile failed: "
               << kConfigMutableFile;
    result = false;
  }
  parameters.insert(parameters.end(), tmp.begin(), tmp.end());
  tmp.clear();
  if (!ParseWorkstationParametersFromFile(kConfigImmutableFile, tmp)) {
    LOG(ERROR) << "ParseWorkstationParametersFromFile failed: "
               << kConfigImmutableFile;
    result = false;
  }
  parameters.insert(parameters.end(), tmp.begin(), tmp.end());
  return result;
}

void AssembleWorkstationParameters(
    std::vector<WorkstationParameter> &parameters,
    const CreateWorkstationMqttRequest &request) {
  for (auto &param : parameters) {
    // 请求参数按 (node_name, key) 覆盖默认值
    for (const auto &req_param : request.params()) {
      if (req_param.node_name() == param.node_name &&
          req_param.key() == param.param_key) {
        param.param_value = req_param.value();
        param.param_type = req_param.type();
        break;
      }
    }
  }
}

}  // namespace greenseer
