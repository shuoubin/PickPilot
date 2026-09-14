#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace greenseer {

struct NecessiContainerNameParts {
  std::string workstation_name;
  std::string version;
};

struct NecessiContainerNameViewParts {
  std::string_view workstation_name;
  std::string_view version;
};

/// Parse "necessi_ws1_1.0.0" -> {workstation_name: "ws1", version: "1.0.0"}
/// Returns nullopt if the name lacks the prefix or has no "_version" tail.
/// Workstation names containing '_' are handled by splitting at the last '_'.
/// 零分配版本：热路径（按容器名建索引、逐帧匹配）优先使用。
inline std::optional<NecessiContainerNameViewParts>
ParseNecessiContainerNameView(std::string_view name, std::string_view prefix) {
  if (name.size() <= prefix.size() ||
      name.compare(0, prefix.size(), prefix) != 0) {
    return std::nullopt;
  }
  const std::string_view rest = name.substr(prefix.size());
  const size_t sep = rest.rfind('_');
  if (sep == std::string_view::npos || sep == 0 || sep + 1 >= rest.size()) {
    return std::nullopt;
  }
  return NecessiContainerNameViewParts{rest.substr(0, sep),
                                       rest.substr(sep + 1)};
}

/// 持有字符串的版本（分配 2 个 string）；仅需要短命比较时用
/// ParseNecessiContainerNameView。
inline std::optional<NecessiContainerNameParts> ParseNecessiContainerName(
    std::string_view name, std::string_view prefix) {
  const auto parts = ParseNecessiContainerNameView(name, prefix);
  if (!parts.has_value()) {
    return std::nullopt;
  }
  return NecessiContainerNameParts{std::string(parts->workstation_name),
                                   std::string(parts->version)};
}

/// Extract version from "necessi_ws1_1.0.0" -> "1.0.0"
inline std::string ExtractVersionFromContainerName(std::string_view name,
                                                   std::string_view prefix) {
  const auto parts = ParseNecessiContainerName(name, prefix);
  return parts ? parts->version : std::string{};
}

/// Check if a container name belongs to a specific workstation
inline bool IsNecessiContainerForWorkstation(
    std::string_view name, std::string_view prefix,
    std::string_view workstation_name) {
  const auto parts = ParseNecessiContainerNameView(name, prefix);
  return parts && parts->workstation_name == workstation_name;
}

}  // namespace greenseer
