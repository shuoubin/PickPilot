#pragma once

namespace greenseer {

/// 校验版本号格式：x.x.x（三段纯数字，段间以单个 '.' 分隔）
inline bool IsStringMatchVersionPattern(std::string_view ver) {
  return std::count(ver.begin(), ver.end(), '.') == 2 && ver.front() != '.' &&
         ver.back() != '.' && ver.find("..") == std::string_view::npos &&
         ver.find_first_not_of("0123456789.") == std::string_view::npos;
}

}  // namespace greenseer
