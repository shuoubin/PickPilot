import { useSyncExternalStore } from "react";
import { greenseer } from "../proto/greenseer.js";
import type { LiveServer, LiveServerState, ServerInfo } from "../types/server";

// 模块级实时状态 store：
// 后端 WS 推送（ServerStatusPush）按 topic 解析 server_id，合并进
// Map<serverId, LiveServerState>。每台服务器的状态对象不可变（任一字段
// 变化即整体换引用），等值帧直接丢弃、不通知任何订阅者；组件可只订阅
// 自己关心的服务器（useLiveServerState），高频资源帧（cpu 每 3s/台）
// 只让对应服务器的单元格重渲染，不再拖垮整页。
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

// 慢字段摘要：status/agentVersion/vips 仅由 15s 的 serverInfo 帧携带且
// 极少变化，单独成快照供页面做行合并与工位分组（分组需要运行时 VIP）；
// 高频资源帧（cpu/memory/disk/containers）不会触碰它
export type SlowServerFields = Pick<
  LiveServerState,
  "status" | "agentVersion" | "vips"
>;

const liveStates = new Map<string, LiveServerState>();
let slowStates = new Map<string, SlowServerFields>();
let containerViews = new Map<
  string,
  ReadonlyMap<string, WorkstationContainerView>
>();

// 全局订阅者：慢字段快照与工位容器视图（均为低频快照，引用不变时
// useSyncExternalStore 不触发重渲染）
const globalListeners = new Set<Listener>();
// 单服务器订阅者：仅对应服务器状态变化时通知
const serverListeners = new Map<string, Set<Listener>>();

function notifyGlobal(): void {
  globalListeners.forEach((listener) => listener());
}

function notifyServer(serverId: string): void {
  serverListeners.get(serverId)?.forEach((listener) => listener());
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

function arraysEqual(a?: string[], b?: string[]): boolean {
  if (a === b) {
    return true;
  }
  if (!a || !b || a.length !== b.length) {
    return false;
  }
  return a.every((value, index) => value === b[index]);
}

function containersEqual(
  a?: LiveServerState["containers"],
  b?: LiveServerState["containers"],
): boolean {
  if (a === b) {
    return true;
  }
  if (!a || !b || a.length !== b.length) {
    return false;
  }
  return a.every((container, index) => {
    const other = b[index];
    return (
      container.name === other.name &&
      container.status === other.status &&
      container.cpuPercent === other.cpuPercent &&
      container.memoryUsedBytes === other.memoryUsedBytes &&
      container.memoryLimitBytes === other.memoryLimitBytes
    );
  });
}

function viewsEqual(
  a: ReadonlyMap<string, WorkstationContainerView>,
  b: ReadonlyMap<string, WorkstationContainerView>,
): boolean {
  if (a.size !== b.size) {
    return false;
  }
  for (const [workstationId, view] of a) {
    const other = b.get(workstationId);
    if (
      !other ||
      other.containerName !== view.containerName ||
      other.containerStatus !== view.containerStatus ||
      other.containerCpuPercent !== view.containerCpuPercent ||
      other.containerMemoryUsedBytes !== view.containerMemoryUsedBytes ||
      other.containerMemoryLimitBytes !== view.containerMemoryLimitBytes
    ) {
      return false;
    }
  }
  return true;
}

// 全局订阅（慢字段摘要 / 工位容器视图）
export function subscribe(listener: Listener): () => void {
  globalListeners.add(listener);
  return () => {
    globalListeners.delete(listener);
  };
}

function subscribeServerState(
  serverId: string,
  listener: Listener,
): () => void {
  let set = serverListeners.get(serverId);
  if (!set) {
    set = new Set();
    serverListeners.set(serverId, set);
  }
  set.add(listener);
  return () => {
    set.delete(listener);
    if (set.size === 0) {
      serverListeners.delete(serverId);
    }
  };
}

export function getSlowStatesSnapshot(): ReadonlyMap<string, SlowServerFields> {
  return slowStates;
}

export function getContainerViewsSnapshot(): ReadonlyMap<
  string,
  ReadonlyMap<string, WorkstationContainerView>
> {
  return containerViews;
}

/** 读取工位当前容器视图（纯读不订阅；供提交时解析容器名等场景用） */
export function getContainerView(
  siteId: string,
  workstationId: string,
): WorkstationContainerView | undefined {
  return containerViews.get(siteId)?.get(workstationId);
}

/** 订阅单台服务器的实时状态；仅该服务器状态变化时触发重渲染 */
export function useLiveServerState(
  serverId: string,
): LiveServerState | undefined {
  return useSyncExternalStore(
    (listener) => subscribeServerState(serverId, listener),
    () => liveStates.get(serverId),
  );
}

/** 订阅单台服务器的慢字段（状态/VIP/Agent版本）；高频资源帧不触发 */
export function useLiveSlowFields(
  serverId: string,
): SlowServerFields | undefined {
  return useSyncExternalStore(
    (listener) => subscribeServerState(serverId, listener),
    () => slowStates.get(serverId),
  );
}

// 将实时状态合并进 HTTP 服务器行；无 live 状态时原样返回
export function mergeLiveServer(
  server: ServerInfo,
  live?: LiveServerState,
): LiveServer {
  return live ? { ...server, ...live } : server;
}

// WS 推送入口：topic 沿用 /greenseer/v1/<site>/server/<server_id>/report/<kind>
// 解析 server_id；push 为 ServerStatusPush（proto3 JSON 经 fromObject 解码）。
// 与上一状态逐字段比较，等值帧直接丢弃（不通知任何订阅者）。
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
      const prev = containerViews.get(report.siteId);
      if (prev && viewsEqual(prev, views)) {
        return;
      }
      const next = new Map(containerViews);
      next.set(report.siteId, views);
      containerViews = next;
      notifyGlobal();
    }
    return;
  }

  const match = TOPIC_PATTERN.exec(topic);
  if (!match) {
    return;
  }
  const serverId = match[1];

  const prev = liveStates.get(serverId) ?? {};
  // 惰性拷贝：仅在确有变化时生成新状态对象
  let next: LiveServerState | null = null;
  let slowChanged = false;

  switch (push.payload) {
    case "serverInfo": {
      const info = push.serverInfo;
      if (info) {
        const status =
          typeof info.status === "number" ? info.status : prev.status;
        const agentVersion =
          info.agentVersion != null ? info.agentVersion : prev.agentVersion;
        const vips = info.vips != null ? info.vips : prev.vips;
        if (
          status !== prev.status ||
          agentVersion !== prev.agentVersion ||
          !arraysEqual(vips, prev.vips)
        ) {
          next = { ...prev, status, agentVersion, vips };
          slowChanged = true;
        }
      }
      break;
    }
    case "cpuReport":
      if (
        push.cpuReport &&
        typeof push.cpuReport.usage === "number" &&
        prev.cpuUsage !== push.cpuReport.usage
      ) {
        next = { ...prev, cpuUsage: push.cpuReport.usage };
      }
      break;
    case "memoryReport": {
      const report = push.memoryReport;
      if (report) {
        const total = toNumber(report.totalBytes);
        const used = toNumber(report.usedBytes);
        if (total != null || used != null) {
          const memoryTotalBytes = total ?? prev.memoryTotalBytes;
          const memoryUsedBytes = used ?? prev.memoryUsedBytes;
          if (
            memoryTotalBytes !== prev.memoryTotalBytes ||
            memoryUsedBytes !== prev.memoryUsedBytes
          ) {
            next = { ...prev, memoryTotalBytes, memoryUsedBytes };
          }
        }
      }
      break;
    }
    case "diskReport": {
      const report = push.diskReport;
      if (report) {
        const total = toNumber(report.totalBytes);
        const used = toNumber(report.usedBytes);
        if (total != null || used != null) {
          const diskTotalBytes = total ?? prev.diskTotalBytes;
          const diskUsedBytes = used ?? prev.diskUsedBytes;
          if (
            diskTotalBytes !== prev.diskTotalBytes ||
            diskUsedBytes !== prev.diskUsedBytes
          ) {
            next = { ...prev, diskTotalBytes, diskUsedBytes };
          }
        }
      }
      break;
    }
    case "containersReport": {
      // 容器状态列表整体替换（上报帧即该服务器当前全量容器）
      const containers = (push.containersReport?.containers ?? []).flatMap(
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
      if (!containersEqual(containers, prev.containers)) {
        next = { ...prev, containers };
      }
      break;
    }
    default:
      break;
  }

  if (!next) {
    return;
  }
  liveStates.set(serverId, next);
  if (slowChanged) {
    const slow = new Map(slowStates);
    slow.set(serverId, {
      status: next.status,
      agentVersion: next.agentVersion,
      vips: next.vips,
    });
    slowStates = slow;
    notifyGlobal();
  }
  notifyServer(serverId);
}
