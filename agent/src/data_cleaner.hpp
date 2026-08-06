#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "timer_thread.hpp"

namespace greenseer {

struct CleanupResult {
  uint64_t deleted_entries = 0;
  uint64_t freed_bytes = 0;
  bool skipped = false;
};

class DataCleaner {
 public:
  DataCleaner(std::filesystem::path data_path, double threshold,
              std::chrono::seconds check_interval);

 private:
  CleanupResult CleanOnAlarm();
  void MonitorLoop();

  static bool IsDateDirectoryName(std::string_view value);
  std::vector<std::string> CollectSortedDates() const;
  CleanupResult DeleteDateBatch(const std::string &date_name) const;
  static uint64_t EstimateDirectorySize(const std::filesystem::path &root);

  const std::filesystem::path data_root_;
  std::chrono::seconds check_interval_;
  double threshold_;
  TimerThread timer_thread_;
};

}  // namespace greenseer
