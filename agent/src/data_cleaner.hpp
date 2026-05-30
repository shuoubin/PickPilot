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
  DataCleaner(std::filesystem::path data_root, double default_threshold,
              std::chrono::seconds check_interval);
  ~DataCleaner();

  DataCleaner(const DataCleaner &) = delete;
  DataCleaner &operator=(const DataCleaner &) = delete;

  // 触发清理。threshold <= 0 时使用当前阈值。
  CleanupResult CleanOnAlarm(double threshold = 0.0);
  void StartMonitoring();
  void StopMonitoring();
  bool UpdateThreshold(double threshold);
  double GetThreshold() const;

 private:
  void MonitorLoop();
  static double GetDiskUsage();
  static bool IsDateDirectoryName(std::string_view value);
  std::vector<std::string> CollectSortedDates() const;
  CleanupResult DeleteDateBatch(const std::string &date_name) const;
  double ResolveThreshold(double threshold) const;
  static uint64_t EstimateDirectorySize(const std::filesystem::path &root);

  const std::filesystem::path data_root_;
  const double default_threshold_;
  const std::chrono::seconds check_interval_;

  std::atomic<double> current_threshold_;
  std::atomic<bool> stop_requested_{false};
  std::thread monitor_thread_;
  std::mutex monitor_mutex_;
  std::condition_variable monitor_cv_;
  std::mutex cleanup_mutex_;
};

}  // namespace greenseer
