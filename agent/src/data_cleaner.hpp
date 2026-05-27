#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <thread>

namespace greenseer {

struct CleanupResult {
  uint64_t deleted_files = 0;
  uint64_t freed_bytes = 0;
  bool skipped = false;
};

class DataCleaner {
 public:
  DataCleaner(std::filesystem::path data_root, uint32_t default_retention_days);
  ~DataCleaner();

  DataCleaner(const DataCleaner &) = delete;
  DataCleaner &operator=(const DataCleaner &) = delete;

  // 一次清理，如果retention_days == 0，则使用默认值。
  // 返回清理结果，包括删除的文件数和释放的磁盘空间。
  CleanupResult CleanOnce(uint32_t retention_days = 0);

  // 启动周期性清理。
  void StartPeriodicCleanup(uint32_t interval_hours);
  // 停止周期性清理。
  void Stop();

 private:
  // 周期性清理循环。
  void PeriodicLoop(uint32_t interval_hours);

  // 删除空目录，从下往上。
  static void RemoveEmptyDirectories(const std::filesystem::path &root);

  const std::filesystem::path data_root_;
  const uint32_t default_retention_days_;

  std::mutex cleanup_mutex_;

  std::thread worker_;
  std::atomic<bool> stop_requested_{false};
  std::mutex cv_mutex_;
  std::condition_variable cv_;
};

}  // namespace greenseer
