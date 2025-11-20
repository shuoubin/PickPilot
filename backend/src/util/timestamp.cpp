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

}  // namespace greenseer