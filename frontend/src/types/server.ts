export const ServerStatus = {
  ONLINE: 1,
  OFFLINE: 2,
  SLEEPING: 3,
} as const;

export function ConvertToServerStatus(num: number) {
  switch (num) {
    case 1:
      return "online";
    case 2:
      return "offline";
    case 3:
      return "sleeping";
    default:
      return "unspecified";
  }
}

export type ServerStatus = (typeof ServerStatus)[keyof typeof ServerStatus];

export const VipRole = {
  UNSPECIFIED: 0,
  MASTER: 1,
  BACKUP: 2,
} as const;

export type VipRole = (typeof VipRole)[keyof typeof VipRole];

export interface VipConfig {
  role: VipRole;
  virtual_ip?: string;
  prefix_len?: number;
  interface_name?: string;
  virtual_router_id?: number;
  priority?: number;
  auth_pass?: string;
  router_id?: string;
  nopreempt?: boolean;
}

export interface ServerInfo {
  id: string;
  name: string;
  ip?: string;
  site_id?: string;
  site_name?: string;
  status: ServerStatus;
  description?: string;
  disk_total_bytes?: string;
  disk_used_bytes?: string;
  disk_usage_percent?: number;
  disk_threshold_percent?: number;
  cpu_usage_percent?: number;
  memory_total_bytes?: string;
  memory_used_bytes?: string;
  vip_configs?: VipConfig[];
  vips?: string[];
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

export interface UpdateServerSettingsRequest {
  id: string;
  disk_threshold_percent: number;
  vip_configs: VipConfig[];
}

export interface UpdateServerSettingsResponse {
  message?: string;
}

export interface ServerSleepRequest {
  id: string;
}

export interface ServerSleepResponse {
  message?: string;
  stopped_containers?: number;
  status?: ServerStatus;
}

export interface ServerWakeRequest {
  id: string;
}

export interface ServerWakeResponse {
  message?: string;
  started_containers?: number;
  vips?: string[];
  status?: ServerStatus;
}
