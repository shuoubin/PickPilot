#include "vip_state.hpp"

#include <filesystem>
#include <fstream>

#include "absl/log/log.h"

namespace greenseer {

namespace {

std::string TrimWhitespace(std::string value) {
  while (!value.empty() && (value.back() == ' ' || value.back() == '\t' ||
                            value.back() == '\n' || value.back() == '\r')) {
    value.pop_back();
  }
  size_t start = 0;
  while (start < value.size() &&
         (value[start] == ' ' || value[start] == '\t' || value[start] == '\n' ||
          value[start] == '\r')) {
    ++start;
  }
  return value.substr(start);
}

std::string VipFromActiveFilename(const std::string &filename) {
  std::string vip = filename;
  for (char &character : vip) {
    if (character == '_') {
      character = '.';
    }
  }
  return vip;
}

std::filesystem::path ActiveVipDir(const std::string &dir) {
  return std::filesystem::path(dir) / "active";
}

std::filesystem::path VipsManifestFile(const std::string &dir) {
  return std::filesystem::path(dir) / "vips";
}

std::vector<std::string> ReadVipsFromManifest(
    const std::filesystem::path &path) {
  std::vector<std::string> vips;
  std::ifstream input(path, std::ios::in);
  if (!input.is_open()) {
    return vips;
  }
  std::string line;
  while (std::getline(input, line)) {
    line = TrimWhitespace(line);
    if (!line.empty()) {
      vips.push_back(line);
    }
  }
  return vips;
}

std::vector<std::string> ReadActiveVipsFromActiveDir(const std::string &dir) {
  std::vector<std::string> vips;
  const auto active_dir = ActiveVipDir(dir);
  std::error_code error;
  if (!std::filesystem::exists(active_dir, error)) {
    return vips;
  }

  for (const auto &entry :
       std::filesystem::directory_iterator(active_dir, error)) {
    if (error || !entry.is_regular_file()) {
      continue;
    }
    std::ifstream input(entry.path(), std::ios::in);
    if (!input.is_open()) {
      continue;
    }
    std::string vip;
    std::getline(input, vip);
    vip = TrimWhitespace(vip);
    if (vip.empty()) {
      vip = VipFromActiveFilename(entry.path().filename().string());
    }
    if (!vip.empty()) {
      vips.push_back(vip);
    }
  }
  return vips;
}

}  // namespace

std::vector<std::string> ReadActiveVipsFromStateDir(const std::string &dir) {
  auto vips = ReadVipsFromManifest(VipsManifestFile(dir));
  if (!vips.empty()) {
    return vips;
  }
  return ReadActiveVipsFromActiveDir(dir);
}

std::vector<std::string> ReadActiveVipsFromStateDirCached(
    const std::string &dir, CachedVipState *cache) {
  if (cache == nullptr) {
    return ReadActiveVipsFromStateDir(dir);
  }

  std::error_code error;
  const auto manifest_path = VipsManifestFile(dir);
  auto manifest_mtime = std::filesystem::last_write_time(manifest_path, error);
  if (error) {
    manifest_mtime = std::filesystem::file_time_type::min();
  }

  if (cache->valid && cache->manifest_mtime == manifest_mtime) {
    return cache->vips;
  }

  auto vips = ReadActiveVipsFromStateDir(dir);
  cache->manifest_mtime = manifest_mtime;
  cache->vips = std::move(vips);
  cache->valid = true;
  return cache->vips;
}

void InvalidateVipStateCache(CachedVipState *cache) {
  if (cache != nullptr) {
    cache->valid = false;
    cache->vips.clear();
  }
}

bool ClearVipStateDir(const std::string &dir) {
  const auto active_dir = ActiveVipDir(dir);
  std::error_code error;
  if (std::filesystem::exists(active_dir, error)) {
    for (const auto &entry :
         std::filesystem::directory_iterator(active_dir, error)) {
      if (error) {
        break;
      }
      std::filesystem::remove(entry.path(), error);
    }
  }

  const auto manifest_file = VipsManifestFile(dir);
  const std::ofstream output(manifest_file, std::ios::trunc);
  if (!output) {
    LOG(ERROR) << "Failed to clear VIP manifest file: " << manifest_file;
    return false;
  }
  return true;
}

}  // namespace greenseer
