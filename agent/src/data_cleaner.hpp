#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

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
  ~DataCleaner();

  DataCleaner(const DataCleaner &) = delete;
  DataCleaner &operator=(const DataCleaner &) = delete;

  // 触发清理
  CleanupResult CleanOnAlarm();
  void StartMonitoring();
  void StopMonitoring();

 private:
  void MonitorLoop();
  static double GetDiskUsage();
  static bool IsDateDirectoryName(std::string_view value);
  std::vector<std::string> CollectSortedDates() const;
  CleanupResult DeleteDateBatch(const std::string &date_name) const;
  static uint64_t EstimateDirectorySize(const std::filesystem::path &root);

  const std::filesystem::path data_root_;
  const std::chrono::seconds check_interval_;

  double threshold_;
  std::atomic<bool> stop_requested_{false};
  std::thread monitor_thread_;
  std::mutex monitor_mutex_;
  std::condition_variable monitor_cv_;
};

}  // namespace greenseer
