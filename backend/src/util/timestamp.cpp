#include "timestamp.hpp"

#include <chrono>
#include <iomanip>
#include <sstream>
#include <string>

namespace greenseer {

std::string GetCurrentTimeString() {
  auto now = std::chrono::system_clock::now();
  auto time_t = std::chrono::system_clock::to_time_t(now);
  auto millon_seconds = std::chrono::duration_cast<std::chrono::milliseconds>(
                            now.time_since_epoch()) %
                        1000;
  std::stringstream time_string;
  std::tm tm_buf{};
  localtime_r(&time_t, &tm_buf);
  time_string << std::put_time(&tm_buf, "%Y-%m-%d_%H:%M:%S");
  time_string << "." << std::setfill('0') << std::setw(3)
              << millon_seconds.count();
  return time_string.str();
}

int64_t TimeStringToUnixTimestamp(const std::string &time_string,
                                  bool nanosec) {
  struct tm time = {};
  std::istringstream sstm(time_string);
  sstm >> std::get_time(&time, "%Y-%m-%d_%H:%M:%S");
  if (sstm.fail()) {
    return -1;
  }
  time.tm_isdst = -1;
  auto result = static_cast<int64_t>(mktime(&time)) * 1000;

  const auto ms_pos = time_string.find_last_of('.');
  if (ms_pos != std::string::npos) {
    const auto ms_str = time_string.substr(ms_pos + 1);
    try {
      result += std::stoi(ms_str);
    } catch (const std::exception &e) {
    }
  }

  if (nanosec) {
    result *= 1000000;
  }

  return result;
}

}  // namespace greenseer