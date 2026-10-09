import type { LiveServer } from "../types/server";
import type { WorkstationInfo } from "../types/workstation";
import { resolveServerWorkstationVips } from "./serverVip";

export interface ServerWithWorkstations {
  server: LiveServer;
  workstations: WorkstationInfo[];
}

const sortByName = (a: WorkstationInfo, b: WorkstationInfo) =>
  a.name.localeCompare(b.name, "zh-CN");

// 分组键 = 后端下发的 (site_id, vip)：各场地复用同一套 VIP 模板时 vip 可能
// 跨场地重复，仅按 vip 匹配会把工位挂到他场服务器行下。site_id 缺失的旧数据
// 归入空串分组，最多退化为孤儿，不会跨场地串挂。\u0000 不会出现在
// site_id/vip 中，避免拼接歧义
const siteVipKey = (siteId: string | undefined, vip: string) =>
  `${siteId ?? ""}\u0000${vip}`;

export function groupWorkstationsByServer(
  servers: LiveServer[],
  workstations: WorkstationInfo[],
): {
  grouped: ServerWithWorkstations[];
  orphans: WorkstationInfo[];
} {
  const bySiteVip = new Map<string, WorkstationInfo[]>();
  for (const ws of workstations) {
    const key = siteVipKey(ws.site_id, ws.vip);
    if (!bySiteVip.has(key)) {
      bySiteVip.set(key, []);
    }
    bySiteVip.get(key)!.push(ws);
  }

  // 每台服务器只解析一次持有的工位 VIP（运行时持有 + 配置内 + 末位 10/11）；
  // 托管集合按场地分别记录，孤儿判定只在工位本场地内查
  const heldVipsByServer = new Map<string, string[]>();
  const heldVipsBySite = new Map<string, Set<string>>();
  for (const server of servers) {
    const heldVips = resolveServerWorkstationVips(server);
    heldVipsByServer.set(server.id, heldVips);
    const site = server.site_id ?? "";
    if (!heldVipsBySite.has(site)) {
      heldVipsBySite.set(site, new Set<string>());
    }
    const siteVips = heldVipsBySite.get(site)!;
    for (const vip of heldVips) {
      siteVips.add(vip);
    }
  }

  const grouped: ServerWithWorkstations[] = servers.map((server) => {
    const seen = new Set<string>();
    const matched: WorkstationInfo[] = [];
    for (const vip of heldVipsByServer.get(server.id) ?? []) {
      const list = bySiteVip.get(siteVipKey(server.site_id, vip));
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
  for (const ws of workstations) {
    if (!heldVipsBySite.get(ws.site_id ?? "")?.has(ws.vip)) {
      orphans.push(ws);
    }
  }
  orphans.sort(sortByName);

  return { grouped, orphans };
}
