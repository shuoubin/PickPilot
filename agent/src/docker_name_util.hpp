#pragma once

#include <string>

namespace greenseer {

inline std::string NormalizeDockerName(const std::string &name) {
  if (!name.empty() && name.front() == '/') {
    return name.substr(1);
  }
  return name;
}

inline bool StartsWithPrefix(const std::string &name,
                             const std::string &prefix) {
  return name.size() >= prefix.size() &&
         name.compare(0, prefix.size(), prefix) == 0;
}

}  // namespace greenseer
