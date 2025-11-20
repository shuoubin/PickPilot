#include "json.hpp"

#include <fstream>
#include <sstream>

#include "absl/log/log.h"
#include "bsoncxx/array/view.hpp"
#include "bsoncxx/document/view.hpp"
#include "bsoncxx/json.hpp"
#include "bsoncxx/types.hpp"

namespace greenseer {
const std::string k_key_params = "params";

const std::string k_key_node_name = "node_name";
const std::string k_key_param_key = "param_key";
const std::string k_key_param_type = "param_type";
const std::string k_key_param_value = "param_value";
const std::string k_key_can_modify = "can_modify";
const std::string k_key_description = "description";

bool ParseJsonFromFile(const std::string &file_path,
                       std::vector<Parameter> &parameters) {
  std::ifstream file(file_path);
  if (!file.is_open()) {
    LOG(ERROR) << "无法打开文件: " << file_path;
    return false;
  }
  std::stringstream buffer;
  buffer << file.rdbuf();
  file.close();
  return ParseJsonFromString(buffer.str(), parameters);
}

bool ParseJsonFromString(const std::string &json_str,
                         std::vector<Parameter> &parameters) {
  try {
    // 使用 bsoncxx 解析 JSON 字符串
    const bsoncxx::document::value doc = bsoncxx::from_json(json_str);
    const bsoncxx::document::view view = doc.view();

    // 获取 params 数组
    auto params_element = view[k_key_params];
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
      const std::string node_name{
          param_view[k_key_node_name].get_string().value};
      const std::string param_key{
          param_view[k_key_param_key].get_string().value};
      const std::string param_value{
          param_view[k_key_param_value].get_string().value};
      const std::string description{
          param_view[k_key_description].get_string().value};

      const int param_type_int = param_view[k_key_param_type].get_int32().value;
      const bool can_modify = param_view[k_key_can_modify].get_bool().value;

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

}  // namespace greenseer