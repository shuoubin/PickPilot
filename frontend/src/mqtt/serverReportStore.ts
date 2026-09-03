import { greenseer } from "../proto/greenseer.js";
import type { LiveServer, LiveServerState, ServerInfo } from "../types/server";

// 模块级 store（useSyncExternalStore 兼容）：
// 后端 WS 推送（ServerStatusPush）按 topic 解析 server_id，合并进
// Map<serverId, LiveServerState>；每次推送生成新的 snapshot，组件通过
// useSyncExternalStore 订阅，再用 mergeLiveServer 把实时数据覆盖到
// 服务器列表行上。
const TOPIC_PATTERN =
  /^\/greenseer\/v1\/[^/]+\/server\/([^/]+)\/report\/(?:status|cpu|memory|disk|containers)$/;

type Listener = () => void;

// 后端解析后的工位容器视图（按 VIP 归属到当前 ONLINE 持有者）：
// 外层按 site_id、内层按 workstation_id，随 WorkstationContainerReport
// 推送整体替换。前端工位表格直接消费，不再跨服务器聚合匹配。
export interface WorkstationContainerView {
  containerName: string;
  containerStatus: number;
  // 容器资源用量：非运行态/采集失败为 0，limit==0 表示无资源数据
  containerCpuPercent: number;
  containerMemoryUsedBytes: number;
  containerMemoryLimitBytes: number;
}

export interface LiveSnapshot {
  states: ReadonlyMap<string, LiveServerState>;
  workstationContainers: ReadonlyMap<
    string,
    ReadonlyMap<string, WorkstationContainerView>
  >;
  version: number;
}

const liveStates = new Map<string, LiveServerState>();
const workstationContainers = new Map<
  string,
  ReadonlyMap<string, WorkstationContainerView>
>();
const listeners = new Set<Listener>();
let snapshot: LiveSnapshot = {
  states: liveStates,
  workstationContainers,
  version: 0,
};

function notify(): void {
  snapshot = {
    states: liveStates,
    workstationContainers,
    version: snapshot.version + 1,
  };
  listeners.forEach((listener) => listener());
}

// protobufjs 的 uint64 解码为 Long，字节数远小于 2^53 时转 number 安全
function toNumber(value: unknown): number | undefined {
  if (typeof value === "number") {
    return value;
  }
  if (
    value &&
    typeof (value as { toNumber?: unknown }).toNumber === "function"
  ) {
    return (value as { toNumber: () => number }).toNumber();
  }
  return undefined;
}

export function subscribe(listener: Listener): () => void {
  listeners.add(listener);
  return () => {
    listeners.delete(listener);
  };
}

export function getSnapshot(): LiveSnapshot {
  return snapshot;
}

// 将实时状态合并进 HTTP 服务器行；无 live 状态时原样返回
export function mergeLiveServer(
  server: ServerInfo,
  states: ReadonlyMap<string, LiveServerState>,
): LiveServer {
  const live = states.get(server.id);
  return live ? { ...server, ...live } : server;
}

// WS 推送入口：topic 沿用 /greenseer/v1/<site>/server/<server_id>/report/<kind>
// 解析 server_id；push 为 ServerStatusPush（proto3 JSON 经 fromObject 解码）。
export function applyPush(
  topic: string,
  push: greenseer.ServerStatusPush,
): void {
  // 工位容器视图：后端按 VIP 归属解析后的推送，按 site 整体替换
  // （topic 为后端合成，不走下方 server 维度解析）
  if (push.payload === "workstationContainerReport") {
    const report = push.workstationContainerReport;
    if (report && typeof report.siteId === "string") {
      const views = new Map<string, WorkstationContainerView>();
      for (const view of report.views ?? []) {
        if (typeof view.workstationId === "string") {
          views.set(view.workstationId, {
            containerName:
              typeof view.containerName === "string" ? view.containerName : "",
            containerStatus:
              typeof view.containerStatus === "number"
                ? view.containerStatus
                : 7,
            containerCpuPercent:
              typeof view.containerCpuPercent === "number"
                ? view.containerCpuPercent
                : 0,
            containerMemoryUsedBytes:
              toNumber(view.containerMemoryUsedBytes) ?? 0,
            containerMemoryLimitBytes:
              toNumber(view.containerMemoryLimitBytes) ?? 0,
          });
        }
      }
      workstationContainers.set(report.siteId, views);
      notify();
    }
    return;
  }

  const match = TOPIC_PATTERN.exec(topic);
  if (!match) {
    return;
  }
  const serverId = match[1];

  const state = liveStates.get(serverId) ?? {};
  switch (push.payload) {
    case "serverInfo": {
      const info = push.serverInfo;
      if (info) {
        if (typeof info.status === "number") {
          state.status = info.status;
        }
        if (info.agentVersion != null) {
          state.agentVersion = info.agentVersion;
        }
        if (info.vips != null) {
          state.vips = info.vips;
        }
      }
      break;
    }
    case "cpuReport":
      if (push.cpuReport && typeof push.cpuReport.usage === "number") {
        state.cpuUsage = push.cpuReport.usage;
      }
      break;
    case "memoryReport": {
      const report = push.memoryReport;
      if (report) {
        const total = toNumber(report.totalBytes);
        const used = toNumber(report.usedBytes);
        if (total != null) {
          state.memoryTotalBytes = total;
        }
        if (used != null) {
          state.memoryUsedBytes = used;
        }
      }
      break;
    }
    case "diskReport": {
      const report = push.diskReport;
      if (report) {
        const total = toNumber(report.totalBytes);
        const used = toNumber(report.usedBytes);
        if (total != null) {
          state.diskTotalBytes = total;
        }
        if (used != null) {
          state.diskUsedBytes = used;
        }
      }
      break;
    }
    case "containersReport":
      // 容器状态列表整体替换（上报帧即该服务器当前全量容器）
      state.containers = (push.containersReport?.containers ?? []).flatMap(
        (container) =>
          typeof container.name === "string" &&
          typeof container.status === "number"
            ? [
                {
                  name: container.name,
                  status: container.status,
                  cpuPercent:
                    typeof container.cpuPercent === "number"
                      ? container.cpuPercent
                      : 0,
                  memoryUsedBytes: toNumber(container.memoryUsedBytes) ?? 0,
                  memoryLimitBytes: toNumber(container.memoryLimitBytes) ?? 0,
                },
              ]
            : [],
      );
      break;
    default:
      break;
  }
  liveStates.set(serverId, state);
  notify();
}
