export const ServerStatus = {
  UNSPECIFIED: 0,
  ONLINE: 1,
  OFFLINE: 2,
  SLEEPING: 3,
} as const;

export type ServerStatus = (typeof ServerStatus)[keyof typeof ServerStatus];

export function ConvertToServerStatus(num: number): string {
  switch (num) {
    case ServerStatus.ONLINE:
      return "online";
    case ServerStatus.OFFLINE:
      return "offline";
    case ServerStatus.SLEEPING:
      return "sleeping";
    default:
      return "unspecified";
  }
}

// 静态信息来自 HTTP；状态/资源/VIP/Agent版本由 MQTT 实时覆盖
export interface ServerInfo {
  id: string;
  name: string;
  ip?: string;
  site_id?: string;
  site_name?: string;
  description?: string;
}

export interface GetServerResponse {
  servers: ServerInfo[];
}

export interface CreateServerRequest {
  name: string;
  ip: string;
  site_id: string;
  description?: string;
}

export interface CreateServerResponse {
  id: string;
  message?: string;
}

export interface DeleteServerRequest {
  id: string;
}

export interface DeleteServerResponse {
  message?: string;
}

// MQTT report/status|cpu|memory|disk 解析后的实时状态
export interface LiveServerState {
  status?: ServerStatus;
  agentVersion?: string;
  vips?: string[];
  cpuUsage?: number; // 0..1
  memoryTotalBytes?: number;
  memoryUsedBytes?: number;
  diskTotalBytes?: number;
  diskUsedBytes?: number;
}
