#pragma once

#include <string>
#include <vector>

namespace greenseer {

std::vector<std::string> ReadActiveVipsFromStateDir(const std::string &dir);
bool ClearVipStateDir(const std::string &dir);

}  // namespace greenseer
