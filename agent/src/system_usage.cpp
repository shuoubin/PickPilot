#include "system_usage.hpp"

#include <sys/statvfs.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <thread>

#include "absl/log/log.h"

namespace greenseer {

namespace {

constexpr auto kCpuSampleInterval = std::chrono::seconds(2);

struct CpuSample {
  uint64_t idle_ticks = 0;
  uint64_t total_ticks = 0;
};

double ClampUsage(double value) {
  if (!std::isfinite(value)) {
    return 0.0;
  }
  return std::clamp(value, 0.0, 1.0);
}

std::optional<CpuSample> ReadCpuSample() {
  std::ifstream input("/proc/stat");
  if (!input.is_open()) {
    LOG(WARNING) << "Failed to open /proc/stat, fallback cpu usage=0";
    return std::nullopt;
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
    return std::nullopt;
  }

  const uint64_t idle_ticks = idle + iowait;
  const uint64_t non_idle_ticks = user + nice + system + irq + softirq + steal;
  return CpuSample{idle_ticks, idle_ticks + non_idle_ticks};
}

double CalculateCpuUsage(const CpuSample &first_sample,
                         const CpuSample &second_sample) {
  if (second_sample.total_ticks <= first_sample.total_ticks) {
    return 0.0;
  }

  const uint64_t total_delta =
      second_sample.total_ticks - first_sample.total_ticks;
  const uint64_t idle_delta =
      second_sample.idle_ticks >= first_sample.idle_ticks
          ? second_sample.idle_ticks - first_sample.idle_ticks
          : 0;
  if (total_delta == 0 || idle_delta > total_delta) {
    return 0.0;
  }

  return ClampUsage(static_cast<double>(total_delta - idle_delta) /
                    static_cast<double>(total_delta));
}

std::atomic<double> &CpuUsageStorage() {
  static std::atomic<double> usage{0.0};
  return usage;
}

}  // namespace

double ByteUsageStats::usage_ratio() const {
  if (total_bytes == 0) {
    return 0.0;
  }
  return ClampUsage(static_cast<double>(used_bytes) /
                    static_cast<double>(total_bytes));
}

ByteUsageStats DiskUsageCollector::Collect(const char *path) {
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

ByteUsageStats MemoryUsageCollector::Collect() {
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

const CpuUsageCollector &CpuUsageCollector::GetInstance() {
  static const CpuUsageCollector kCollector;
  return kCollector;
}

CpuUsageCollector::CpuUsageCollector() {
  CpuUsageStorage().store(0.0, std::memory_order_relaxed);
  std::thread(&CpuUsageCollector::Run).detach();
}

double CpuUsageCollector::GetLatestUsage() {
  return CpuUsageStorage().load(std::memory_order_relaxed);
}

void CpuUsageCollector::Run() {
  std::optional<CpuSample> previous_sample = ReadCpuSample();
  while (true) {
    std::this_thread::sleep_for(kCpuSampleInterval);

    const auto current_sample = ReadCpuSample();
    if (!current_sample.has_value()) {
      continue;
    }
    if (previous_sample.has_value() &&
        current_sample->total_ticks > previous_sample->total_ticks) {
      CpuUsageStorage().store(
          CalculateCpuUsage(*previous_sample, *current_sample),
          std::memory_order_relaxed);
    }
    previous_sample = current_sample;
  }
}

}  // namespace greenseer
