import type { LiveServer } from "../types/server";
import type { WorkstationInfo } from "../types/workstation";
import { resolveServerWorkstationVips } from "./serverVip";

export interface ServerWithWorkstations {
  server: LiveServer;
  workstations: WorkstationInfo[];
}

const sortByName = (a: WorkstationInfo, b: WorkstationInfo) =>
  a.name.localeCompare(b.name, "zh-CN");

export function groupWorkstationsByServer(
  servers: LiveServer[],
  workstations: WorkstationInfo[],
): {
  grouped: ServerWithWorkstations[];
  orphans: WorkstationInfo[];
} {
  const byVip = new Map<string, WorkstationInfo[]>();
  for (const ws of workstations) {
    const vip = ws.vip;
    if (!byVip.has(vip)) {
      byVip.set(vip, []);
    }
    byVip.get(vip)!.push(ws);
  }

  // 每台服务器只解析一次持有的工位 VIP（运行时持有 + 配置内 + 末位 10/11）
  const heldVipsByServer = new Map<string, string[]>();
  const serverVips = new Set<string>();
  for (const server of servers) {
    const heldVips = resolveServerWorkstationVips(server);
    heldVipsByServer.set(server.id, heldVips);
    for (const vip of heldVips) {
      serverVips.add(vip);
    }
  }

  const grouped: ServerWithWorkstations[] = servers.map((server) => {
    const seen = new Set<string>();
    const matched: WorkstationInfo[] = [];
    for (const vip of heldVipsByServer.get(server.id) ?? []) {
      const list = byVip.get(vip);
      if (!list) {
        continue;
      }
      for (const ws of list) {
        if (!seen.has(ws.workstation_id)) {
          seen.add(ws.workstation_id);
          matched.push(ws);
        }
      }
    }
    matched.sort(sortByName);
    return { server, workstations: matched };
  });

  const orphans: WorkstationInfo[] = [];
  for (const [vip, list] of byVip) {
    if (!serverVips.has(vip)) {
      orphans.push(...list);
    }
  }
  orphans.sort(sortByName);

  return { grouped, orphans };
}
