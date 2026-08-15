import type { ServerInfo, VipConfig } from "../types/server";
import { VipRole } from "../types/server";

export const ALLOWED_VIP_LAST_OCTETS = [10, 11] as const;

export const VIP_FORMAT_INVALID_MESSAGE = "虚拟IP格式无效";
export const VIP_LAST_OCTET_RULE_MESSAGE = "虚拟IP末位仅允许 10 或 11";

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

// Rules mirrored in backend/src/http/vip_validation.cpp (ValidateVipConfigs)，
// 校验顺序与错误文案均与后端逐字一致（跨服务器冲突对应 server_api.cpp）。
export function validateVipConfigs(
  configs: VipConfig[],
  currentServer: ServerInfo,
  allServers: ServerInfo[],
): string | null {
  const activeConfigs = configs.filter(
    (config) => config.role !== VipRole.UNSPECIFIED,
  );

  const virtualIps = new Set<string>();
  const routerIds = new Set<number>();
  for (const config of activeConfigs) {
    if (!config.virtual_ip) {
      return "虚拟IP不能为空";
    }
    if (getIpv4LastOctet(config.virtual_ip) === null) {
      return VIP_FORMAT_INVALID_MESSAGE;
    }
    if (!isAllowedVipLastOctet(config.virtual_ip)) {
      return VIP_LAST_OCTET_RULE_MESSAGE;
    }
    if (!config.interface_name) {
      return "网卡名称不能为空";
    }
    if (!config.virtual_router_id) {
      return "virtual_router_id不能为0";
    }
    if (!config.priority) {
      return "priority不能为0";
    }
    if (!config.auth_pass) {
      return "VRRP密码不能为空";
    }
    if (!config.router_id) {
      return "router_id不能为空";
    }
    if (!config.prefix_len) {
      return "prefix_len不能为0";
    }
    if (virtualIps.has(config.virtual_ip)) {
      return `虚拟IP重复: ${config.virtual_ip}`;
    }
    virtualIps.add(config.virtual_ip);
    if (routerIds.has(config.virtual_router_id)) {
      return `virtual_router_id重复: ${config.virtual_router_id}`;
    }
    routerIds.add(config.virtual_router_id);
  }

  const masterCount = activeConfigs.filter(
    (config) => config.role === VipRole.MASTER,
  ).length;
  if (masterCount > 1) {
    return "每台服务器最多只能配置 1 个Master VIP";
  }

  for (const config of activeConfigs) {
    if (config.role !== VipRole.MASTER) {
      continue;
    }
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
      return `站点已有${config.virtual_ip}的Master服务器: ${conflict.name}`;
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
