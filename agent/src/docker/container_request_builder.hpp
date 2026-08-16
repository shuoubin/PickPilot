#pragma once

#include "container_mqtt.pb.h"

namespace greenseer {

// 将 CreateContainerMqttRequest 映射为 docker create 请求体（JSON）
std::string BuildCreateContainerConfig(
    const CreateContainerMqttRequest &request);

}  // namespace greenseer
