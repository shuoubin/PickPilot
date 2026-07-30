#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace greenseer {

struct CachedVipState {
  std::filesystem::file_time_type manifest_mtime{};
  std::vector<std::string> vips;
  bool valid = false;
};

std::vector<std::string> ReadActiveVipsFromStateDir(const std::string &dir);
std::vector<std::string> ReadActiveVipsFromStateDirCached(
    const std::string &dir, CachedVipState *cache);
void InvalidateVipStateCache(CachedVipState *cache);
bool ClearVipStateDir(const std::string &dir);

}  // namespace greenseer
