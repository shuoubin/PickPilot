import { greenseer } from "../proto/greenseer.js";
import type { LiveServer, LiveServerState, ServerInfo } from "../types/server";

// 模块级 store（useSyncExternalStore 兼容）：
// MQTT 上报按 topic 解析 server_id，合并进 Map<serverId, LiveServerState>；
// 每次上报生成新的 snapshot，组件通过 useSyncExternalStore 订阅，
// 再用 mergeLiveServer 把实时数据覆盖到服务器列表行上。
const TOPIC_PATTERN =
  /^\/greenseer\/v1\/[^/]+\/server\/([^/]+)\/report\/(?:status|cpu|memory|disk|containers)$/;

type Listener = () => void;

export interface LiveSnapshot {
  states: ReadonlyMap<string, LiveServerState>;
  version: number;
}

const liveStates = new Map<string, LiveServerState>();
const listeners = new Set<Listener>();
let snapshot: LiveSnapshot = { states: liveStates, version: 0 };

function notify(): void {
  snapshot = { states: liveStates, version: snapshot.version + 1 };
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

// 将 MQTT live 状态合并进 HTTP 服务器行；无 live 状态时原样返回
export function mergeLiveServer(
  server: ServerInfo,
  states: ReadonlyMap<string, LiveServerState>,
): LiveServer {
  const live = states.get(server.id);
  return live ? { ...server, ...live } : server;
}

export function applyMessage(topic: string, payload: Uint8Array): void {
  const match = TOPIC_PATTERN.exec(topic);
  if (!match) {
    return;
  }
  const serverId = match[1];

  let report: greenseer.ServerReport;
  try {
    report = greenseer.ServerReport.decode(payload);
  } catch {
    return;
  }

  const state = liveStates.get(serverId) ?? {};
  if (report.serverInfo) {
    const info = report.serverInfo;
    if (typeof info.status === "number") {
      state.status = info.status;
    }
    if (info.agentVersion != null) {
      state.agentVersion = info.agentVersion;
    }
    if (info.vips != null) {
      state.vips = info.vips;
    }
  } else if (report.cpuReport && typeof report.cpuReport.usage === "number") {
    state.cpuUsage = report.cpuReport.usage;
  } else if (report.memoryReport) {
    const total = toNumber(report.memoryReport.totalBytes);
    const used = toNumber(report.memoryReport.usedBytes);
    if (total != null) {
      state.memoryTotalBytes = total;
    }
    if (used != null) {
      state.memoryUsedBytes = used;
    }
  } else if (report.diskReport) {
    const total = toNumber(report.diskReport.totalBytes);
    const used = toNumber(report.diskReport.usedBytes);
    if (total != null) {
      state.diskTotalBytes = total;
    }
    if (used != null) {
      state.diskUsedBytes = used;
    }
  } else if (report.containersReport) {
    // 容器状态列表整体替换（retained 上报即该服务器当前全量 necessi 容器）
    state.containers = (report.containersReport.containers ?? []).flatMap(
      (container) =>
        typeof container.name === "string" &&
        typeof container.status === "number"
          ? [{ name: container.name, status: container.status }]
          : [],
    );
  }
  liveStates.set(serverId, state);
  notify();
}
