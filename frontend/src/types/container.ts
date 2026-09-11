// 容器状态取值与 agent 侧 docker_client.hpp 的 ContainerState 一致
// （proto 不在容器上报中重复定义枚举，按 int32 透传）：
//   0 CREATED / 1 RESTARTING / 2 RUNNING / 3 REMOVING /
//   4 PAUSED / 5 EXITED / 6 DEAD / 7 UNSPECIFIED /
//   8 HEALTHY / 9 UNHEALTHY
// 8/9 为 running 细分：仅配置了 healthcheck 的容器上报（按 docker
// inspect State.Health.Status），无 healthcheck 的仍为 RUNNING(2)
export const ContainerStatus = {
  CREATED: 0,
  RESTARTING: 1,
  RUNNING: 2,
  REMOVING: 3,
  PAUSED: 4,
  EXITED: 5,
  DEAD: 6,
  UNSPECIFIED: 7,
  HEALTHY: 8,
  UNHEALTHY: 9,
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
  [ContainerStatus.HEALTHY]: "healthy",
  [ContainerStatus.UNHEALTHY]: "unhealthy",
};

export function containerStatusLabel(status: number): string {
  return STATUS_LABELS[status as ContainerStatus] ?? "unspecified";
}

/** 运行态：RUNNING，或 RUNNING 的 healthcheck 细分（HEALTHY/UNHEALTHY） */
export function isContainerRunning(status: number): boolean {
  return (
    status === ContainerStatus.RUNNING ||
    status === ContainerStatus.HEALTHY ||
    status === ContainerStatus.UNHEALTHY
  );
}

/** 运行态含 RESTARTING（资源展示口径） */
export function isContainerRunningLike(status: number): boolean {
  return isContainerRunning(status) || status === ContainerStatus.RESTARTING;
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

/** start/stop/restart/remove 容器命令请求（backend 按 workstation_id 经 MQTT
 * 工位主题下发到当前托管该工位的 agent；容器标识用容器名） */
export interface DefaultContainerRequest {
  container_id: string;
  workstation_id: string;
}

export interface DefaultContainerResponse {
  message?: string;
}
