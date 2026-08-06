#include "system_usage.hpp"

#include <sys/statvfs.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>

#include "absl/log/log.h"

namespace greenseer {

ByteUsageStats SystemUsageCollector::CollectDiskUsage(const char *path) {
  struct statvfs stat {};
  if (statvfs(path, &stat) != 0) {
    LOG(WARNING) << "Failed to stat filesystem usage for path: " << path;
    return {};
  }

  const uint64_t total = static_cast<uint64_t>(stat.f_blocks) *
                         static_cast<uint64_t>(stat.f_frsize);
  const uint64_t available = static_cast<uint64_t>(stat.f_bavail) *
                             static_cast<uint64_t>(stat.f_frsize);
  const uint64_t used = total > available ? total - available : 0;
  return ByteUsageStats{total, used};
}

ByteUsageStats SystemUsageCollector::CollectMemoryUsage() {
  std::ifstream input("/proc/meminfo");
  if (!input.is_open()) {
    LOG(WARNING) << "Failed to open /proc/meminfo, fallback memory usage=0";
    return {};
  }

  uint64_t mem_total = 0;
  uint64_t mem_available = 0;
  uint64_t mem_free = 0;
  uint64_t buffers = 0;
  uint64_t cached = 0;
  bool has_mem_available = false;

  std::string line;
  while (std::getline(input, line)) {
    std::istringstream line_stream(line);
    std::string key;
    uint64_t value_kb = 0;
    if (!(line_stream >> key >> value_kb)) {
      continue;
    }
    if (!key.empty() && key.back() == ':') {
      key.pop_back();
    }
    const uint64_t value_bytes = value_kb * 1024;

    if (key == "MemTotal") {
      mem_total = value_bytes;
    } else if (key == "MemAvailable") {
      mem_available = value_bytes;
      has_mem_available = true;
    } else if (key == "MemFree") {
      mem_free = value_bytes;
    } else if (key == "Buffers") {
      buffers = value_bytes;
    } else if (key == "Cached") {
      cached = value_bytes;
    }
  }

  if (mem_total == 0) {
    LOG(WARNING) << "Failed to parse /proc/meminfo, fallback memory usage=0";
    return {};
  }
  if (!has_mem_available) {
    mem_available = mem_free + buffers + cached;
  }

  const uint64_t used =
      mem_total > mem_available ? mem_total - mem_available : 0;
  return ByteUsageStats{mem_total, used};
}

double SystemUsageCollector::CollectCpuUsage() {
  static constexpr auto kMinSampleInterval = std::chrono::seconds(1);

  struct PrevUsage {
    uint64_t idle_ticks{};
    uint64_t total_ticks{};
    double usage{};
    std::chrono::steady_clock::time_point last_sample_time{};
    std::mutex lock{};
  };

  static PrevUsage prev{};
  const std::lock_guard lock(prev.lock);

  const auto now = std::chrono::steady_clock::now();
  if (prev.last_sample_time.time_since_epoch().count() > 0 &&
      now - prev.last_sample_time < kMinSampleInterval) {
    return prev.usage;
  }
  prev.last_sample_time = now;

  std::ifstream input("/proc/stat");
  if (!input.is_open()) {
    LOG(WARNING) << "Failed to open /proc/stat, fallback cpu usage=0";
    prev.usage = 0.0;
    return 0.0;
  }

  std::string cpu_label;
  uint64_t user = 0;
  uint64_t nice = 0;
  uint64_t system = 0;
  uint64_t idle = 0;
  uint64_t iowait = 0;
  uint64_t irq = 0;
  uint64_t softirq = 0;
  uint64_t steal = 0;
  if (!(input >> cpu_label >> user >> nice >> system >> idle >> iowait >> irq >>
        softirq >> steal) ||
      cpu_label != "cpu") {
    LOG(WARNING) << "Failed to parse /proc/stat, fallback cpu usage=0";
    prev.usage = 0.0;
    return 0.0;
  }

  const uint64_t idle_ticks = idle + iowait;
  const uint64_t non_idle_ticks = user + nice + system + irq + softirq + steal;
  const uint64_t total_ticks = idle_ticks + non_idle_ticks;

  double usage = 0.0;
  if (prev.total_ticks > 0 && total_ticks > prev.total_ticks) {
    const uint64_t total_delta = total_ticks - prev.total_ticks;
    const uint64_t idle_delta =
        idle_ticks >= prev.idle_ticks ? idle_ticks - prev.idle_ticks : 0;
    if (total_delta > 0 && idle_delta <= total_delta) {
      usage = std::clamp(static_cast<double>(total_delta - idle_delta) /
                             static_cast<double>(total_delta),
                         0.0, 1.0);
    }
  }

  prev.idle_ticks = idle_ticks;
  prev.total_ticks = total_ticks;
  prev.usage = usage;
  return usage;
}

double ByteUsageStats::usage_ratio() const {
  return std::clamp(
      static_cast<double>(used_bytes) / static_cast<double>(total_bytes), 0.0,
      1.0);
}

}  // namespace greenseer
