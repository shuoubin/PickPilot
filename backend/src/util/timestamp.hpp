#pragma once

#include <string>

namespace greenseer {

std::string GetCurrentTimeString();

// 假定time_string是本地时间
int64_t TimeStringToUnixTimestamp(const std::string &time_string,
                                  bool nanosec = false);

}  // namespace greenseer