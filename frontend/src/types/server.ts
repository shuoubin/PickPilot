import type { ContainerInfo } from "./container";

export const ServerStatus = {
  UNSPECIFIED: 0,
  ONLINE: 1,
  OFFLINE: 2,
  SLEEPING: 3,
} as const;

export type ServerStatus = (typeof ServerStatus)[keyof typeof ServerStatus];

const STATUS_LABELS: Record<ServerStatus, string> = {
  [ServerStatus.UNSPECIFIED]: "unspecified",
  [ServerStatus.ONLINE]: "online",
  [ServerStatus.OFFLINE]: "offline",
  [ServerStatus.SLEEPING]: "sleeping",
};

export function serverStatusLabel(status: number): string {
  return STATUS_LABELS[status as ServerStatus] ?? "unspecified";
}

const STATUS_BADGES: Record<ServerStatus, "success" | "warning" | "error"> = {
  [ServerStatus.UNSPECIFIED]: "error",
  [ServerStatus.ONLINE]: "success",
  [ServerStatus.OFFLINE]: "error",
  [ServerStatus.SLEEPING]: "warning",
};

export function serverStatusBadge(
  status: ServerStatus,
): "success" | "warning" | "error" {
  return STATUS_BADGES[status] ?? "error";
}

export const VipRole = {
  UNSPECIFIED: 0,
  MASTER: 1,
  BACKUP: 2,
} as const;

export type VipRole = (typeof VipRole)[keyof typeof VipRole];

export const ServerType = {
  UNSPECIFIED: 0,
  NORMAL: 1,
  PALLET: 2,
} as const;

export type ServerType = (typeof ServerType)[keyof typeof ServerType];

const TYPE_LABELS: Record<ServerType, string> = {
  [ServerType.UNSPECIFIED]: "分拣",
  [ServerType.NORMAL]: "分拣",
  [ServerType.PALLET]: "码笼",
};

export function serverTypeLabel(type?: number): string {
  return TYPE_LABELS[type as ServerType] ?? "分拣";
}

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

// 静态信息来自 HTTP；状态/资源/VIP/Agent版本由 MQTT 实时覆盖。
// status/vips 为 live 合并视图字段（VIP 展示助手用），HTTP 响应本身不含。
export interface ServerInfo {
  id: string;
  name: string;
  ip?: string;
  site_id?: string;
  site_name?: string;
  description?: string;
  vip_configs?: VipConfig[];
  type?: ServerType;
  status?: ServerStatus;
  vips?: string[];
}

export interface GetServerResponse {
  servers: ServerInfo[];
  version?: string;
}

export interface CreateServerRequest {
  name: string;
  ip: string;
  site_id: string;
  type?: ServerType;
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

// MQTT report/status|cpu|memory|disk|containers 解析后的实时状态
export interface LiveServerState {
  status?: ServerStatus;
  agentVersion?: string;
  vips?: string[];
  cpuUsage?: number; // 0..1
  memoryTotalBytes?: number;
  memoryUsedBytes?: number;
  diskTotalBytes?: number;
  diskUsedBytes?: number;
  containers?: ContainerInfo[];
}

/** 表格行数据：HTTP 静态字段与 MQTT 实时字段合并后的视图 */
export type LiveServer = ServerInfo & LiveServerState;

export interface NecessiVersion {
  version: string;
  is_local: boolean;
}

export interface ListServerVersionsRequest {
  id: string;
}

export interface ListServerVersionsResponse {
  versions: NecessiVersion[];
  message?: string;
}

export interface PullServerVersionRequest {
  id: string;
  version: string;
}

export interface PullServerVersionResponse {
  message?: string;
}

export interface UpdateServerSettingsRequest {
  id: string;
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
  status?: ServerStatus;
}

export interface ServerWakeRequest {
  id: string;
}

export interface ServerWakeResponse {
  message?: string;
  status?: ServerStatus;
}

// ============ Agent 版本更新 ============

/** 远程 registry tag 与 agent 本地镜像的合并版本列表（is_local 区分来源） */
export interface ListAgentVersionsResponse {
  versions: NecessiVersion[];
  message?: string;
}

/** 新容器配置覆盖：空数组 = 继承旧容器克隆配置，非空 = 完整替换 */
export interface UpdateAgentRequest {
  id: string;
  version: string;
  env: string[];
  entrypoint: string[];
  volumes: string[];
  /** 镜像来源：true = 只认本机已有镜像（预置/离线），false = 从 registry 拉取 */
  use_local_image: boolean;
}

export interface UpdateAgentResponse {
  message?: string;
}

/** agent 当前启动配置（更新弹窗预填；entrypoint 为完整启动命令） */
export interface GetAgentConfigResponse {
  env: string[];
  entrypoint: string[];
  volumes: string[];
  message?: string;
}
