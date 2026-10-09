#pragma once

#include <string_view>

#include "server_util.pb.h"

namespace greenseer {

// necessi 发布镜像在 Jihulab registry 上的公共前缀
inline constexpr std::string_view kNecessiReleaseImagePrefix =
    "registry.jihulab.com/yincheng/necessi/release";
inline constexpr std::string_view kNecessiPalletImagePrefix =
    "registry.jihulab.com/yincheng/necessi/pallet";

inline std::string_view NecessiImagePrefix(ServerType type) {
  return (type == SERVER_TYPE_PALLET) ? kNecessiPalletImagePrefix
                                      : kNecessiReleaseImagePrefix;
}

}  // namespace greenseer
