export const ServerStatus = {
  ONLINE: 1,
  OFFLINE: 2,
} as const;

export function ConvertToServerStatus(num: number) {
  switch (num) {
    case 1:
      return "online";
    case 2:
      return "offline";
    default:
      return "unspecified";
  }
}

export type ServerStatus = (typeof ServerStatus)[keyof typeof ServerStatus];

export interface ServerInfo {
  id: string;
  name: string;
  vip?: string;
  ip?: string;
  site_id?: string;
  site_name?: string;
  status: ServerStatus;
  description?: string;
  disk_total_bytes?: string; // uint64 serialized as string
  disk_used_bytes?: string; // uint64 serialized as string
  disk_usage_percent?: number;
  disk_threshold_percent?: number;
  cpu_usage_percent?: number;
  memory_total_bytes?: string; // uint64 serialized as string
  memory_used_bytes?: string; // uint64 serialized as string
}

export interface GetServerResponse {
  servers: ServerInfo[];
}

export interface CreateServerRequest {
  name: string;
  ip: string;
  site_id: string;
  site_name?: string;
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

export interface UpdateServerRequest {
  id: string;
  disk_threshold_percent: number;
}

export interface UpdateServerResponse {
  message?: string;
}
