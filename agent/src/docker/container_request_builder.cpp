#include "container_request_builder.hpp"

#include <absl/log/log.h>
#include <absl/strings/str_join.h>
#include <crow/json.h>

#include <cstdint>
#include <exception>
#include <string>
#include <utility>
#include <vector>

#include "container_mqtt.pb.h"

namespace greenseer {

namespace {

// MB → bytes；先提升为 int64 防止 int32 溢出
int64_t MbToBytes(int32_t memory_mb) {
  return static_cast<int64_t>(memory_mb) * 1024 * 1024;
}

}  // namespace

std::string BuildCreateContainerConfig(
    const CreateContainerMqttRequest &request) {
  crow::json::wvalue body;
  body["Image"] = request.image();
  if (request.cmd_size() > 0) {
    body["Cmd"] =
        std::vector<std::string>(request.cmd().begin(), request.cmd().end());
  }
  if (request.env_size() > 0) {
    body["Env"] =
        std::vector<std::string>(request.env().begin(), request.env().end());
  }
  // workstation_id 由 backend 放进 env 下发，agent 不处理

  if (request.volumes_size() > 0) {
    body["HostConfig"]["Binds"] = std::vector<std::string>(
        request.volumes().begin(), request.volumes().end());
  }
  if (request.memory() > 0) {
    body["HostConfig"]["Memory"] = MbToBytes(request.memory());
  }
  if (request.shm_size() > 0) {
    body["HostConfig"]["ShmSize"] = MbToBytes(request.shm_size());
  }
  switch (request.network()) {
    case NETWORK_MODE_BRIDGE:
      body["HostConfig"]["NetworkMode"] = "bridge";
      break;
    case NETWORK_MODE_HOST:
      body["HostConfig"]["NetworkMode"] = "host";
      break;
    case NETWORK_MODE_NONE:
      body["HostConfig"]["NetworkMode"] = "none";
      break;
    default:
      break;  // UNSPECIFIED → 不设置，docker 默认 bridge
  }
  if (!request.restart().empty()) {
    body["HostConfig"]["RestartPolicy"]["Name"] = request.restart();
  }
  if (request.cpus_size() > 0) {
    // repeated string → CpusetCpus（如 ["0","1"] → "0,1"）
    body["HostConfig"]["CpusetCpus"] = absl::StrJoin(request.cpus(), ",");
  }
  if (!request.gpus().empty()) {
    // 数组字段用整体赋值（链式 wvalue[index] 赋值会产出字符串而非数组）
    crow::json::wvalue device_request;
    device_request["Driver"] = "nvidia";
    device_request["Capabilities"] =
        std::vector<std::vector<std::string>>{{"gpu"}};
    if (request.gpus() == "all") {
      device_request["Count"] = -1;
    } else {
      try {
        device_request["Count"] = std::stoi(request.gpus());
      } catch (const std::exception &) {
        LOG(WARNING) << "Invalid gpus value, fallback to all: "
                     << request.gpus();
        device_request["Count"] = -1;
      }
    }
    body["HostConfig"]["DeviceRequests"] =
        std::vector<crow::json::wvalue>{std::move(device_request)};
  }
  return body.dump();
}

}  // namespace greenseer
