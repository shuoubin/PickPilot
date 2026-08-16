#pragma once

#include <string>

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
  std::string host_sleeping_marker_path;
  // 上报周期（main 的 TimerThread）
  int status_report_interval_seconds = 15;
  int resource_report_interval_seconds = 3;
};

}  // namespace greenseer
