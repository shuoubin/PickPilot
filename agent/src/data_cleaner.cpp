#include "data_cleaner.hpp"

#include <sys/statvfs.h>

#include <cctype>
#include <chrono>
#include <set>
#include <string_view>
#include <system_error>
#include <vector>

#include "absl/log/log.h"

namespace greenseer {

namespace fs = std::filesystem;

namespace {
constexpr auto kDefaultCheckInterval = std::chrono::seconds(60);
}  // namespace

DataCleaner::DataCleaner(fs::path data_path, double default_threshold,
                         std::chrono::seconds check_interval)
    : data_root_(std::move(data_path)),
      default_threshold_(default_threshold),
      check_interval_(check_interval > std::chrono::seconds::zero()
                          ? check_interval
                          : kDefaultCheckInterval),
      current_threshold_(default_threshold_ > 0.0 && default_threshold_ <= 1.0
                             ? default_threshold_
                             : 0.8) {
  auto canonical_path = std::filesystem::weakly_canonical(data_root_);
  static constexpr std::array kForbiddenPaths = {
      "/",     "/bin", "/boot", "/dev", "/etc", "/home", "/lib", "/proc",
      "/root", "/run", "/sbin", "/sys", "/tmp", "/usr",  "/var", "/data",
  };
  for (const auto *forbidden : kForbiddenPaths) {
    if (canonical_path == std::filesystem::path(forbidden)) {
      LOG(ERROR) << "necessi_data_path is set to a dangerous path: "
                 << data_root_.string() << " (resolved: " << canonical_path
                 << "). Refusing to start data cleanup.";
      exit(EXIT_FAILURE);
    }
  }
  if (!std::filesystem::is_directory(canonical_path)) {
    LOG(WARNING) << "necessi_data_path does not exist or is not a directory: "
                 << canonical_path << ". Data cleanup will be skipped until "
                 << "the directory is created.";
  }
}

DataCleaner::~DataCleaner() { StopMonitoring(); }

CleanupResult DataCleaner::CleanOnAlarm(double threshold) {
  if (!cleanup_mutex_.try_lock()) {
    LOG(INFO) << "Data cleanup already in progress, ignore duplicated trigger";
    return {.deleted_entries = 0, .freed_bytes = 0, .skipped = true};
  }
  const std::lock_guard lock(cleanup_mutex_, std::adopt_lock);

  const double effective_threshold = threshold > 0.0 && threshold <= 1.0
                                         ? threshold
                                         : ResolveThreshold(GetThreshold());

  CleanupResult total_result;

  std::error_code error;
  if (!fs::exists(data_root_, error) || !fs::is_directory(data_root_, error)) {
    LOG(WARNING) << "Data root does not exist or is not a directory: "
                 << data_root_;
    return total_result;
  }

  while (GetDiskUsage() >= effective_threshold) {
    const auto sorted_dates = CollectSortedDates();
    if (sorted_dates.empty()) {
      LOG(WARNING) << "Disk is still in alarm but no date directory can be "
                      "deleted under: "
                   << data_root_;
      break;
    }

    const std::string &oldest_date = sorted_dates.front();
    const CleanupResult round_result = DeleteDateBatch(oldest_date);
    total_result.deleted_entries += round_result.deleted_entries;
    total_result.freed_bytes += round_result.freed_bytes;
    if (round_result.deleted_entries == 0) {
      LOG(WARNING) << "Failed to delete any entries for date: " << oldest_date
                   << ", stopping to avoid infinite cleanup loop";
      break;
    }

    LOG(INFO) << "Deleted one cleanup round for date " << oldest_date
              << ", removed entries=" << round_result.deleted_entries
              << ", freed bytes=" << round_result.freed_bytes;
  }

  LOG(INFO) << "Alarm cleanup finished: deleted "
            << total_result.deleted_entries << " entries, freed "
            << total_result.freed_bytes
            << " bytes, threshold=" << effective_threshold;
  return total_result;
}

void DataCleaner::StartMonitoring() {
  const std::lock_guard monitor_lock(monitor_mutex_);
  if (monitor_thread_.joinable()) {
    return;
  }
  stop_requested_.store(false);
  monitor_thread_ = std::thread(&DataCleaner::MonitorLoop, this);
  LOG(INFO) << "Started disk cleanup monitor, interval="
            << check_interval_.count()
            << "s, threshold=" << current_threshold_.load();
}

void DataCleaner::StopMonitoring() {
  {
    const std::lock_guard monitor_lock(monitor_mutex_);
    if (!monitor_thread_.joinable()) {
      return;
    }
    stop_requested_.store(true);
  }
  monitor_cv_.notify_all();
  monitor_thread_.join();
  LOG(INFO) << "Stopped disk cleanup monitor";
}

bool DataCleaner::UpdateThreshold(double threshold) {
  if (threshold <= 0.0 || threshold > 1.0) {
    LOG(WARNING) << "Ignore invalid disk cleanup threshold: " << threshold;
    return false;
  }
  current_threshold_.store(threshold);
  monitor_cv_.notify_all();
  LOG(INFO) << "Disk cleanup threshold updated to " << threshold;
  return true;
}

double DataCleaner::GetThreshold() const { return current_threshold_.load(); }

void DataCleaner::MonitorLoop() {
  while (!stop_requested_.load()) {
    const double threshold = current_threshold_.load();
    const double usage = GetDiskUsage();
    if (usage >= threshold) {
      LOG(INFO) << "Disk usage reached threshold, usage=" << usage
                << ", threshold=" << threshold
                << ", start cleanup in monitor loop";
      CleanOnAlarm(threshold);
    }

    std::unique_lock wait_lock(monitor_mutex_);
    monitor_cv_.wait_for(wait_lock, check_interval_,
                         [this] { return stop_requested_.load(); });
  }
}

double DataCleaner::GetDiskUsage() {
  struct statvfs stat {};
  if (statvfs("/", &stat) != 0) {
    LOG(WARNING) << "statvfs(/) failed, fallback disk usage=0";
    return 0.0;
  }
  const uint64_t total = stat.f_blocks * stat.f_frsize;
  if (total == 0) {
    return 0.0;
  }
  const uint64_t available = stat.f_bavail * stat.f_frsize;
  const uint64_t used = total - available;
  return static_cast<double>(used) / static_cast<double>(total);
}

bool DataCleaner::IsDateDirectoryName(std::string_view value) {
  if (value.size() != 10 || value[4] != '-' || value[7] != '-') {
    return false;
  }
  for (size_t i = 0; i < value.size(); ++i) {
    if (i == 4 || i == 7) {
      continue;
    }
    if (std::isdigit(static_cast<unsigned char>(value[i])) == 0) {
      return false;
    }
  }
  return true;
}

std::vector<std::string> DataCleaner::CollectSortedDates() const {
  std::set<std::string> unique_dates;
  std::error_code error;
  for (auto workstation_it = fs::directory_iterator(
           data_root_, fs::directory_options::skip_permission_denied, error);
       workstation_it != fs::directory_iterator();
       workstation_it.increment(error)) {
    if (error) {
      error.clear();
      continue;
    }
    if (!workstation_it->is_directory(error)) {
      continue;
    }
    for (auto category_it = fs::directory_iterator(
             workstation_it->path(),
             fs::directory_options::skip_permission_denied, error);
         category_it != fs::directory_iterator();
         category_it.increment(error)) {
      if (error) {
        error.clear();
        continue;
      }
      if (!category_it->is_directory(error)) {
        continue;
      }
      for (auto date_it = fs::directory_iterator(
               category_it->path(),
               fs::directory_options::skip_permission_denied, error);
           date_it != fs::directory_iterator(); date_it.increment(error)) {
        if (error) {
          error.clear();
          continue;
        }
        if (!date_it->is_directory(error)) {
          continue;
        }
        const std::string date_name = date_it->path().filename().string();
        if (IsDateDirectoryName(date_name)) {
          unique_dates.insert(date_name);
        }
      }
    }
  }
  return {unique_dates.begin(), unique_dates.end()};
}

CleanupResult DataCleaner::DeleteDateBatch(const std::string &date_name) const {
  CleanupResult result;
  std::error_code error;
  for (auto workstation_it = fs::directory_iterator(
           data_root_, fs::directory_options::skip_permission_denied, error);
       workstation_it != fs::directory_iterator();
       workstation_it.increment(error)) {
    if (error) {
      error.clear();
      continue;
    }
    if (!workstation_it->is_directory(error)) {
      continue;
    }
    for (auto category_it = fs::directory_iterator(
             workstation_it->path(),
             fs::directory_options::skip_permission_denied, error);
         category_it != fs::directory_iterator();
         category_it.increment(error)) {
      if (error) {
        error.clear();
        continue;
      }
      if (!category_it->is_directory(error)) {
        continue;
      }
      const fs::path target = category_it->path() / date_name;
      if (!fs::exists(target, error) || !fs::is_directory(target, error)) {
        continue;
      }
      const uint64_t estimated_size = EstimateDirectorySize(target);
      const auto removed_entries = fs::remove_all(target, error);
      if (error) {
        LOG(WARNING) << "Failed to remove date directory " << target << ": "
                     << error.message();
        error.clear();
        continue;
      }
      result.deleted_entries += removed_entries;
      result.freed_bytes += estimated_size;
    }
  }
  return result;
}

double DataCleaner::ResolveThreshold(double threshold) const {
  if (threshold > 0.0 && threshold <= 1.0) {
    return threshold;
  }
  if (default_threshold_ > 0.0 && default_threshold_ <= 1.0) {
    return default_threshold_;
  }
  return 0.8;
}

uint64_t DataCleaner::EstimateDirectorySize(const fs::path &root) {
  uint64_t total_size = 0;
  std::error_code error;
  for (auto it = fs::recursive_directory_iterator(
           root, fs::directory_options::skip_permission_denied, error);
       it != fs::recursive_directory_iterator(); it.increment(error)) {
    if (error) {
      error.clear();
      continue;
    }
    if (!it->is_regular_file(error)) {
      continue;
    }
    const auto size = it->file_size(error);
    if (error) {
      error.clear();
      continue;
    }
    total_size += static_cast<uint64_t>(size);
  }
  return total_size;
}

}  // namespace greenseer
