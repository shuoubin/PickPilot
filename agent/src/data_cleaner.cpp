#include "data_cleaner.hpp"

#include <algorithm>
#include <chrono>
#include <system_error>
#include <vector>

#include "absl/log/log.h"

namespace greenseer {

namespace fs = std::filesystem;

DataCleaner::DataCleaner(fs::path data_root, uint32_t default_retention_days)
    : data_root_(std::move(data_root)),
      default_retention_days_(default_retention_days) {}

DataCleaner::~DataCleaner() { Stop(); }

CleanupResult DataCleaner::CleanOnce(uint32_t retention_days) {
  if (!cleanup_mutex_.try_lock()) {
    LOG(INFO) << "Data cleanup already in progress, skipping";
    return {.deleted_files = 0, .freed_bytes = 0, .skipped = true};
  }
  const std::lock_guard lock(cleanup_mutex_, std::adopt_lock);

  if (retention_days == 0) {
    retention_days = default_retention_days_;
  }

  CleanupResult result;

  std::error_code error;
  if (!fs::exists(data_root_, error) || !fs::is_directory(data_root_, error)) {
    LOG(WARNING) << "Data root does not exist or is not a directory: "
                 << data_root_;
    return result;
  }

  const auto cutoff =
      fs::file_time_type::clock::now() -
      std::chrono::hours(static_cast<uint64_t>(retention_days) * 24);

  struct PendingRemoval {
    fs::path path;
    std::uintmax_t size;
  };
  std::vector<PendingRemoval> to_remove;

  for (auto it = fs::recursive_directory_iterator(
           data_root_, fs::directory_options::skip_permission_denied, error);
       it != fs::recursive_directory_iterator(); it.increment(error)) {
    if (error) {
      LOG(WARNING) << "Directory iteration error: " << error.message();
      error.clear();
      continue;
    }

    const auto &entry = *it;
    if (!entry.is_regular_file(error)) {
      continue;
    }

    auto mtime = entry.last_write_time(error);
    if (error) {
      error.clear();
      continue;
    }

    if (mtime < cutoff) {
      auto file_size = entry.file_size(error);
      if (error) {
        file_size = 0;
        error.clear();
      }
      to_remove.push_back({entry.path(), file_size});
    }
  }

  for (const auto &item : to_remove) {
    if (fs::remove(item.path, error)) {
      result.deleted_files++;
      result.freed_bytes += item.size;
    } else if (error) {
      LOG(WARNING) << "Failed to remove " << item.path << ": "
                   << error.message();
      error.clear();
    }
  }

  RemoveEmptyDirectories(data_root_);

  LOG(INFO) << "Data cleanup finished: deleted " << result.deleted_files
            << " files, freed " << result.freed_bytes << " bytes"
            << " (retention=" << retention_days << " days)";
  return result;
}

void DataCleaner::RemoveEmptyDirectories(const fs::path &root) {
  std::error_code error;
  // 收集目录，然后从下往上删除。
  std::vector<fs::path> dirs;
  for (auto it = fs::recursive_directory_iterator(
           root, fs::directory_options::skip_permission_denied, error);
       it != fs::recursive_directory_iterator(); it.increment(error)) {
    if (error) {
      error.clear();
      continue;
    }
    if (it->is_directory(error)) {
      dirs.push_back(it->path());
    }
  }

  // 从深到浅排序。
  std::sort(dirs.begin(), dirs.end(),
            [](const fs::path &lhs, const fs::path &rhs) { return lhs > rhs; });

  for (const auto &dir : dirs) {
    if (fs::is_empty(dir, error) && !error) {
      fs::remove(dir, error);
      if (error) {
        error.clear();
      }
    }
  }
}

void DataCleaner::StartPeriodicCleanup(uint32_t interval_hours) {
  if (worker_.joinable()) {
    LOG(WARNING) << "Periodic cleanup already running";
    return;
  }
  stop_requested_.store(false);
  worker_ = std::thread(&DataCleaner::PeriodicLoop, this, interval_hours);
}

void DataCleaner::Stop() {
  stop_requested_.store(true);
  cv_.notify_all();
  if (worker_.joinable()) {
    worker_.join();
  }
}

void DataCleaner::PeriodicLoop(uint32_t interval_hours) {
  LOG(INFO) << "Periodic data cleanup started: interval=" << interval_hours
            << "h, retention=" << default_retention_days_
            << " days, path=" << data_root_;

  // 立即执行一次清理。
  CleanOnce();

  while (!stop_requested_.load()) {
    std::unique_lock lock(cv_mutex_);
    cv_.wait_for(lock, std::chrono::hours(interval_hours),
                 [this] { return stop_requested_.load(); });
    if (stop_requested_.load()) {
      break;
    }
    CleanOnce();
  }

  LOG(INFO) << "Periodic data cleanup stopped";
}

}  // namespace greenseer
