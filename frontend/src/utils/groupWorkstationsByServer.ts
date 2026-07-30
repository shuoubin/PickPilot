import type { ServerInfo } from "../types/server";
import type { WorkstationDisplayInfo } from "../types/workstation";
import { resolveServerWorkstationVips } from "./serverVip";

export interface ServerWithWorkstations {
  server: ServerInfo;
  workstations: WorkstationDisplayInfo[];
}

const sortByName = (a: WorkstationDisplayInfo, b: WorkstationDisplayInfo) =>
  a.name.localeCompare(b.name, "zh-CN");

export function groupWorkstationsByServer(
  servers: ServerInfo[],
  workstations: WorkstationDisplayInfo[],
): {
  grouped: ServerWithWorkstations[];
  orphans: WorkstationDisplayInfo[];
} {
  const byVip = new Map<string, WorkstationDisplayInfo[]>();
  for (const ws of workstations) {
    const vip = ws.vip;
    if (!byVip.has(vip)) {
      byVip.set(vip, []);
    }
    byVip.get(vip)!.push(ws);
  }

  const serverVips = new Set<string>();
  for (const server of servers) {
    for (const vip of resolveServerWorkstationVips(server)) {
      serverVips.add(vip);
    }
  }

  const grouped: ServerWithWorkstations[] = servers.map((server) => {
    const heldVips = resolveServerWorkstationVips(server);
    const seen = new Set<string>();
    const matched: WorkstationDisplayInfo[] = [];
    for (const vip of heldVips) {
      for (const ws of byVip.get(vip) ?? []) {
        if (!seen.has(ws.id)) {
          seen.add(ws.id);
          matched.push(ws);
        }
      }
    }
    matched.sort(sortByName);
    return { server, workstations: matched };
  });

  const orphans: WorkstationDisplayInfo[] = [];
  for (const [vip, list] of byVip) {
    if (!serverVips.has(vip)) {
      orphans.push(...list);
    }
  }
  orphans.sort(sortByName);

  return { grouped, orphans };
}
