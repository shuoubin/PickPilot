#pragma once

#include <string>
#include <vector>

#include "db/workstation_dao.hpp"
#include "workstation_mqtt.pb.h"

namespace greenseer {

// 解析工位参数 JSON（config_json 或 configs/*.json 文件），"params"
// 数组元素键为
// node_name/param_key/param_type/param_value/can_modify/description；失败返回
// false
bool ParseWorkstationParametersFromJson(const std::string &json,
                                        std::vector<WorkstationParameter> &out);
// 读取单个参数 JSON 文件（best-effort，文件不存在或解析失败返回 false）
bool ParseWorkstationParametersFromFile(std::string_view file_path,
                                        std::vector<WorkstationParameter> &out);
// 加载默认参数文件 configs/workstation-parameter-{mutable,immutable}.json
// （相对 cwd，与 develop 行为一致；best-effort，失败仅记日志并返回 false）
bool LoadDefaultWorkstationParameters(std::vector<WorkstationParameter> &out);
// 请求 params 按 (node_name, key) 覆盖默认值（value + type）
void AssembleWorkstationParameters(std::vector<WorkstationParameter> &params,
                                   const CreateWorkstationMqttRequest &request);

}  // namespace greenseer
