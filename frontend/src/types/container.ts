// 容器状态取值与 agent 侧 docker_client.hpp 的 ContainerState 一致
// （proto 不在容器上报中重复定义枚举，按 int32 透传）：
//   0 CREATED / 1 RESTARTING / 2 RUNNING / 3 REMOVING /
//   4 PAUSED / 5 EXITED / 6 DEAD / 7 UNSPECIFIED
export const ContainerStatus = {
  CREATED: 0,
  RESTARTING: 1,
  RUNNING: 2,
  REMOVING: 3,
  PAUSED: 4,
  EXITED: 5,
  DEAD: 6,
  UNSPECIFIED: 7,
} as const;

export type ContainerStatus =
  (typeof ContainerStatus)[keyof typeof ContainerStatus];

const STATUS_LABELS: Record<ContainerStatus, string> = {
  [ContainerStatus.CREATED]: "created",
  [ContainerStatus.RESTARTING]: "restarting",
  [ContainerStatus.RUNNING]: "running",
  [ContainerStatus.REMOVING]: "removing",
  [ContainerStatus.PAUSED]: "paused",
  [ContainerStatus.EXITED]: "exited",
  [ContainerStatus.DEAD]: "dead",
  [ContainerStatus.UNSPECIFIED]: "unspecified",
};

export function containerStatusLabel(status: number): string {
  return STATUS_LABELS[status as ContainerStatus] ?? "unspecified";
}

/** UNSPECIFIED 视为无容器（与旧 gRPC 分支 hasContainer 语义一致） */
export function hasContainer(
  container?: ContainerInfo | null,
): container is ContainerInfo {
  return container != null && container.status !== ContainerStatus.UNSPECIFIED;
}

/** MQTT report/containers 上报的单个容器条目 */
export interface ContainerInfo {
  name: string;
  status: number;
  /** 容器 CPU 百分比（0~100+，多核可超 100）；非运行态/采集失败为 0 */
  cpuPercent?: number;
  /** 容器内存用量/限制（字节）；无资源数据为 0 */
  memoryUsedBytes?: number;
  memoryLimitBytes?: number;
}

/** start/stop/restart/remove 容器命令请求（backend 按 site_id+vip 经 MQTT
 * 下发到持有该 VIP 的 agent；容器标识用容器名） */
export interface DefaultContainerRequest {
  container_id: string;
  site_id: string;
  vip: string;
}

export interface DefaultContainerResponse {
  message?: string;
}
