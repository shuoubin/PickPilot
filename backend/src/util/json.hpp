#pragma once

#include <string>
#include <vector>

#include "parameter.hpp"
namespace greenseer {

bool ParseJsonFromFile(const std::string &file_path,
                       std::vector<Parameter> &parameters);
bool ParseJsonFromString(const std::string &json_str,
                         std::vector<Parameter> &parameters);

}  // namespace greenseer