#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "parameter.hpp"
namespace greenseer {

bool ParseJsonFromFile(std::string_view file_path,
                       std::vector<Parameter> &parameters);
bool ParseJsonFromString(const std::string &json_str,
                         std::vector<Parameter> &parameters);

}  // namespace greenseer