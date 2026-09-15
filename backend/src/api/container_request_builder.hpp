#pragma once

#include <string>

#include "container_mqtt.pb.h"
#include "server_mqtt.pb.h"

namespace greenseer {

// start/stop/restart/remove 的 MQTT 载荷都是 DefaultContainerMqttRequest，
// 按 payload_case 装入对应 oneof 字段（container_api 单条命令与批量执行器
// 共用）
inline ServerMqttRequest BuildDefaultContainerRequest(
    ServerMqttRequest::PayloadCase payload_case,
    const std::string &container_id) {
  ServerMqttRequest mqtt_request;
  DefaultContainerMqttRequest *container = nullptr;
  switch (payload_case) {
    case ServerMqttRequest::kStartContainerMqtt:
      container = mqtt_request.mutable_start_container_mqtt();
      break;
    case ServerMqttRequest::kStopContainerMqtt:
      container = mqtt_request.mutable_stop_container_mqtt();
      break;
    case ServerMqttRequest::kRestartContainerMqtt:
      container = mqtt_request.mutable_restart_container_mqtt();
      break;
    case ServerMqttRequest::kRemoveContainerMqtt:
      container = mqtt_request.mutable_remove_container_mqtt();
      break;
    default:
      return mqtt_request;
  }
  container->set_container_id(container_id);
  return mqtt_request;
}

}  // namespace greenseer
