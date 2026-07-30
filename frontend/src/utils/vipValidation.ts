import type { ServerInfo, VipConfig } from "../types/server";
import { VipRole } from "../types/server";

export const ALLOWED_VIP_LAST_OCTETS = [10, 11] as const;

export const VIP_LAST_OCTET_RULE_MESSAGE = "虚拟 IP 末位仅允许 10 或 11";

export function getIpv4LastOctet(vip: string): number | null {
  const parts = vip.trim().split(".");
  if (parts.length !== 4) {
    return null;
  }
  const isValid = parts.every((part) => {
    if (!/^\d+$/.test(part)) {
      return false;
    }
    const num = Number(part);
    return num >= 0 && num <= 255;
  });
  if (!isValid) {
    return null;
  }
  return Number(parts[3]);
}

export function isAllowedVipLastOctet(vip: string): boolean {
  const lastOctet = getIpv4LastOctet(vip);
  if (lastOctet === null) {
    return false;
  }
  return (ALLOWED_VIP_LAST_OCTETS as readonly number[]).includes(lastOctet);
}

// Rules mirrored in backend/src/api/server_api.cpp (ValidateVipConfigs).
export function validateVipConfigs(
  configs: VipConfig[],
  currentServer: ServerInfo,
  allServers: ServerInfo[],
): string | null {
  const activeConfigs = configs.filter(
    (config) => config.role !== VipRole.UNSPECIFIED,
  );
  const masterConfigs = activeConfigs.filter(
    (config) => config.role === VipRole.MASTER,
  );
  if (masterConfigs.length > 1) {
    return "每台服务器最多只能配置 1 个 Master VIP";
  }

  const virtualIps = new Set<string>();
  const routerIds = new Set<number>();
  for (const config of activeConfigs) {
    if (!config.virtual_ip) {
      return "虚拟 IP 不能为空";
    }
    if (!isAllowedVipLastOctet(config.virtual_ip)) {
      return VIP_LAST_OCTET_RULE_MESSAGE;
    }
    if (virtualIps.has(config.virtual_ip)) {
      return `虚拟 IP 重复: ${config.virtual_ip}`;
    }
    virtualIps.add(config.virtual_ip);
    if (config.virtual_router_id != null) {
      if (routerIds.has(config.virtual_router_id)) {
        return `VRID 重复: ${config.virtual_router_id}`;
      }
      routerIds.add(config.virtual_router_id);
    }
  }

  for (const config of masterConfigs) {
    const conflict = allServers.find(
      (server) =>
        server.id !== currentServer.id &&
        server.site_id === currentServer.site_id &&
        server.vip_configs?.some(
          (item) =>
            item.role === VipRole.MASTER &&
            item.virtual_ip === config.virtual_ip,
        ),
    );
    if (conflict) {
      return `站点 ${currentServer.site_name || currentServer.site_id} 已有 ${config.virtual_ip} 的 Master：${conflict.name}`;
    }
  }

  return null;
}

export function defaultVipConfigFormValues(
  server: ServerInfo | null,
  index = 0,
): VipConfig {
  return {
    role: VipRole.BACKUP,
    virtual_ip: "10.0.0.10",
    prefix_len: 24,
    interface_name: "enp6s0",
    virtual_router_id: 50 + index,
    priority: 90,
    auth_pass: "",
    router_id: server?.name ?? "",
    nopreempt: true,
  };
}
