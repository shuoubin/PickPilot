#pragma once

namespace greenseer {

struct ByteUsageStats {
  uint64_t total_bytes = 0;
  uint64_t used_bytes = 0;
};

class SystemUsageCollector {
 public:
  static ByteUsageStats CollectDiskUsage(const char *path = "/");
  static ByteUsageStats CollectMemoryUsage();
  static double CollectCpuUsage();
};

}  // namespace greenseer
