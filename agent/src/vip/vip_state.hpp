#pragma once

#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

namespace greenseer {

std::vector<std::string> ReadActiveVipsFromStateDir(const std::string &dir);
bool ClearVipStateDir(const std::string &dir);

// 带 mtime 缓存的 VIP 状态读取。状态上报线程与命令线程并发访问，
// 内部加锁保证缓存读写安全。
class CachedVipState {
 public:
  // 状态上报线程调用：mtime 未变时返回缓存副本，否则重读 state dir
  std::vector<std::string> ReadActiveVips(const std::string &state_dir);

  // 命令线程调用：VIP 配置变更/休眠/唤醒后使缓存失效
  void Invalidate();

 private:
  std::mutex mutex_;
  std::filesystem::file_time_type manifest_mtime_{};
  std::vector<std::string> vips_;
  bool valid_ = false;
};

}  // namespace greenseer
