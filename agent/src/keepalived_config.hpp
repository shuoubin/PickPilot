#pragma once

#include <string>

#include "google/protobuf/repeated_ptr_field.h"
#include "server.pb.h"

namespace greenseer {

std::string RenderKeepalivedConf(
    const google::protobuf::RepeatedPtrField<VipConfig> &configs);

}  // namespace greenseer
