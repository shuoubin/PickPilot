#pragma once

#include <cstdint>

namespace greenseer {

struct ByteUsageStats {
  uint64_t total_bytes = 0;
  uint64_t used_bytes = 0;

  double usage_ratio() const;
};

class DiskUsageCollector {
 public:
  static ByteUsageStats Collect(const char *path = "/");
};

class MemoryUsageCollector {
 public:
  static ByteUsageStats Collect();
};

class CpuUsageCollector {
 public:
  static const CpuUsageCollector &GetInstance();

  static double GetLatestUsage();

 private:
  CpuUsageCollector();
  static void Run();
};

}  // namespace greenseer
