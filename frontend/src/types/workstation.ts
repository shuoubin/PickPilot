export interface WorkstationInfo {
  id: string;
  name: string;
  description: string;
  serverId: string;
  watchdog_port: number;
  visualization_port: number;
  control_robot_server_port: number;
  control_plc_server_port: number;
  receive_weight_server_port: number;
  send_weight_server_port: number;
}
