import type { ServerInfo } from "../types/server";
import type { WorkstationDisplayInfo } from "../types/workstation";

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

  const serverVips = new Set(
    servers.map((s) => s.vip).filter((vip): vip is string => Boolean(vip)),
  );

  const grouped: ServerWithWorkstations[] = servers.map((server) => {
    const vip = server.vip ?? "";
    const matched = vip ? (byVip.get(vip) ?? []).slice().sort(sortByName) : [];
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
