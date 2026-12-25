#pragma once

#include <string>

#include "server_util.pb.h"

namespace greenseer {

// agent 运行时配置：main() 从 absl flags 构建一次，注入各模块。
struct AgentConfig {
  // MQTT 连接（mqtt/mqtt_publisher）
  std::string mqtt_broker_host;
  int mqtt_broker_port = 1883;
  std::string agent_ip;
  std::string site_id;
  std::string server_id;
  // MongoDB（身份解析 + 工位数据库操作）
  std::string mongodb_uri;
  // 命令执行（command/command_handler）
  std::string docker_host;
  std::string vip_state_dir;
  std::string keepalived_container_name;
  std::string keepalived_config_path;
  std::string necessi_container_prefix;
  // necessi 工位容器的宿主挂载路径前缀（本地调试可指向可挂载目录）
  std::string necessi_host_path = "/data/necessi";
  // necessi 工位容器的 GPU 请求（all/N；留空则不申请 GPU，便于无 GPU 环境调试）
  std::string necessi_gpus = "all";
  // 本机服务器类型（决定 necessi 镜像仓库前缀；默认分拣）
  ServerType server_type = SERVER_TYPE_NORMAL;
  // agent 自更新的容器名前缀（groom 匹配范围与自身容器名解析均用它；
  // 测试/隔离部署可覆盖，默认与部署契约一致）
  std::string agent_container_prefix;
  std::string host_sleeping_marker_path;
  // 上报周期（main 的 TimerThread）
  int status_report_interval_seconds = 15;
  int resource_report_interval_seconds = 3;
};

}  // namespace greenseer
