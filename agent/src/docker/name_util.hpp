#pragma once

namespace greenseer {

inline std::string NormalizeDockerName(std::string_view name) {
  if (!name.empty() && name.front() == '/') {
    return std::string(name.substr(1));
  }
  return std::string(name);
}

inline bool StartsWithPrefix(std::string_view name, std::string_view prefix) {
  return name.size() >= prefix.size() &&
         name.compare(0, prefix.size(), prefix) == 0;
}

}  // namespace greenseer
