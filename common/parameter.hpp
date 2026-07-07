#pragma once

#include <string>

namespace greenseer {

enum class ParameterType {
  STRING = 0,
  DOUBLE = 1,
  INT = 2,
  STRING_ARRAY = 3,
  DOUBLE_ARRAY = 4,
  BOOL = 5,
};

struct Parameter {
  std::string node_name;
  std::string param_key;
  ParameterType param_type;
  std::string param_value;
  bool can_modify;
  std::string description;
};

}  // namespace greenseer
