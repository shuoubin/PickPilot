#pragma once

namespace greenseer {

inline constexpr bool ContainsNonAscii(std::string_view text) {
  for (const unsigned char ch : text) {
    if (ch >= 0x80) {
      return true;
    }
  }
  return false;
}

}  // namespace greenseer