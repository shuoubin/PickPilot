import type { ServerInfo, VipConfig } from "../types/server";
import { ServerStatus, VipRole } from "../types/server";
import { isAllowedVipLastOctet } from "./vipValidation";

export interface ServerVipDisplayItem {
  vip: string;
  role: VipRole;
  /** 是否已在 keepalived 运行时持有（MASTER）或已部署生效（BACKUP） */
  applied: boolean;
  /** 本机 runtime 是否持有该 VIP */
  holding: boolean;
}

export function formatVipRoleLabel(
  role: VipRole,
  applied = true,
  holding = applied,
): string {
  const roleName =
    role === VipRole.MASTER
      ? "Master"
      : role === VipRole.BACKUP
        ? "Backup"
        : "运行中";
  if (role === VipRole.BACKUP) {
    return roleName;
  }
  if (role === VipRole.MASTER && !holding) {
    return `${roleName} 待应用`;
  }
  if (!applied) {
    return `${roleName} 待应用`;
  }
  return roleName;
}

export function formatSavedVipConfigLine(config: VipConfig): string {
  return `${config.virtual_ip} (${formatVipRoleLabel(config.role, true)})`;
}

export function getVipRoleColor(
  role: VipRole,
  applied: boolean,
  holding = applied,
): string {
  if (role === VipRole.MASTER) {
    return holding ? "#52c41a" : "#faad14";
  }
  if (role === VipRole.BACKUP) {
    return holding ? "#1677ff" : "#faad14";
  }
  if (!applied) {
    return "#faad14";
  }
  return "#52c41a";
}

export function getServerRuntimeVips(server: ServerInfo): string[] {
  if (server.status !== ServerStatus.ONLINE) {
    return [];
  }
  if (server.vips && server.vips.length > 0) {
    return [...new Set(server.vips)];
  }
  return [];
}

export function buildRuntimeVipSet(server: ServerInfo): Set<string> {
  return new Set(getServerRuntimeVips(server));
}

export function getActiveVipConfigs(server: ServerInfo): VipConfig[] {
  return (
    server.vip_configs?.filter(
      (config) =>
        config.role !== VipRole.UNSPECIFIED &&
        config.virtual_ip &&
        config.virtual_ip.trim(),
    ) ?? []
  );
}

export function getMasterVipConfigs(server: ServerInfo): VipConfig[] {
  return getActiveVipConfigs(server).filter(
    (config) => config.role === VipRole.MASTER,
  );
}

export function serverHasMasterVipConfig(server: ServerInfo): boolean {
  return getMasterVipConfigs(server).length > 0;
}

function isVipConfigRuntimeApplied(
  config: VipConfig,
  server: ServerInfo,
  runtimeSet: Set<string>,
): boolean {
  if (config.role === VipRole.BACKUP) {
    return server.status === ServerStatus.ONLINE;
  }
  if (config.role === VipRole.MASTER) {
    return runtimeSet.has(config.virtual_ip!);
  }
  return false;
}

/** 配置中有 MASTER VIP 尚未在运行时持有 */
export function isVipConfigPendingApply(server: ServerInfo): boolean {
  if (server.status !== ServerStatus.ONLINE) {
    return false;
  }
  const masterConfigs = getMasterVipConfigs(server);
  if (masterConfigs.length === 0) {
    return false;
  }
  const runtimeSet = buildRuntimeVipSet(server);
  return masterConfigs.some((config) => !runtimeSet.has(config.virtual_ip!));
}

/** VIP 应用后运行时状态已与配置一致 */
export function isVipApplyConverged(server: ServerInfo): boolean {
  const configs = getActiveVipConfigs(server);
  if (configs.length === 0) {
    return getServerRuntimeVips(server).length === 0;
  }
  if (!serverHasMasterVipConfig(server)) {
    return true;
  }
  return !isVipConfigPendingApply(server);
}

function sortVipDisplayItems(
  items: ServerVipDisplayItem[],
): ServerVipDisplayItem[] {
  return items.slice().sort((a, b) => {
    const aIsMaster = a.role === VipRole.MASTER;
    const bIsMaster = b.role === VipRole.MASTER;
    if (aIsMaster !== bIsMaster) {
      return aIsMaster ? -1 : 1;
    }
    if (a.applied !== b.applied) {
      return a.applied ? -1 : 1;
    }
    return a.vip.localeCompare(b.vip);
  });
}

/** 表格 VIP 列：仅展示 vip_configs 中的地址 */
export function getServerVipDisplayItems(
  server: ServerInfo,
): ServerVipDisplayItem[] {
  const configs = getActiveVipConfigs(server);
  if (configs.length === 0) {
    return [];
  }

  const runtimeSet = buildRuntimeVipSet(server);
  return sortVipDisplayItems(
    configs.map((config) => {
      const holding = runtimeSet.has(config.virtual_ip!);
      return {
        vip: config.virtual_ip!,
        role: config.role,
        applied: isVipConfigRuntimeApplied(config, server, runtimeSet),
        holding,
      };
    }),
  );
}

/** 本机 runtime 持有的、可用于工位关联的全部 VIP（配置内且末位为 10/11） */
export function resolveServerWorkstationVips(server: ServerInfo): string[] {
  const runtimeSet = buildRuntimeVipSet(server);
  const vips: string[] = [];
  for (const config of getActiveVipConfigs(server)) {
    const virtualIp = config.virtual_ip?.trim();
    if (
      !virtualIp ||
      !runtimeSet.has(virtualIp) ||
      !isAllowedVipLastOctet(virtualIp)
    ) {
      continue;
    }
    vips.push(virtualIp);
  }
  return [...new Set(vips)].sort((a, b) => a.localeCompare(b));
}

export function normalizeVipConfigForForm(
  config: VipConfig,
  serverName: string,
): VipConfig {
  return {
    role: config.role ?? VipRole.UNSPECIFIED,
    virtual_ip: config.virtual_ip ?? "",
    prefix_len: config.prefix_len ?? 24,
    interface_name: config.interface_name ?? "enp6s0",
    virtual_router_id: config.virtual_router_id ?? 50,
    priority: config.priority ?? (config.role === VipRole.BACKUP ? 90 : 100),
    auth_pass: config.auth_pass ?? "",
    router_id: config.router_id ?? serverName,
    nopreempt: config.nopreempt ?? true,
  };
}
