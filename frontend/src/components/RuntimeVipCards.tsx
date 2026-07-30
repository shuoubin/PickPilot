"use client";
import React from "react";
import { Badge, Typography } from "antd";
import type { ServerInfo } from "../types/server";
import { ServerStatus } from "../types/server";
import {
  formatVipRoleLabel,
  getServerRuntimeVips,
  getServerVipDisplayItems,
  getVipRoleColor,
} from "../utils/serverVip";

function arraysEqual(a?: string[], b?: string[]): boolean {
  const left = a ?? [];
  const right = b ?? [];
  if (left.length !== right.length) {
    return false;
  }
  return left.every((value, index) => value === right[index]);
}

function vipConfigsEqual(
  a?: ServerInfo["vip_configs"],
  b?: ServerInfo["vip_configs"],
): boolean {
  if ((a?.length ?? 0) !== (b?.length ?? 0)) {
    return false;
  }
  return (a ?? []).every((config, index) => {
    const other = b?.[index];
    return (
      other != null &&
      config.role === other.role &&
      config.virtual_ip === other.virtual_ip
    );
  });
}

function runtimeVipPropsEqual(
  prev: { server: ServerInfo },
  next: { server: ServerInfo },
): boolean {
  const a = prev.server;
  const b = next.server;
  return (
    a.id === b.id &&
    a.status === b.status &&
    arraysEqual(a.vips, b.vips) &&
    vipConfigsEqual(a.vip_configs, b.vip_configs)
  );
}

function RuntimeVipCards({ server }: { server: ServerInfo }) {
  if (server.status !== ServerStatus.ONLINE) {
    return <Typography.Text type="secondary">-</Typography.Text>;
  }

  const items = getServerVipDisplayItems(server);

  if (items.length === 0) {
    const runtimeVips = getServerRuntimeVips(server);
    if (runtimeVips.length > 0) {
      return (
        <Typography.Text type="warning">
          存在未配置的运行时 VIP：{runtimeVips.join(", ")}
        </Typography.Text>
      );
    }
    return <Typography.Text type="secondary">-</Typography.Text>;
  }

  return (
    <div style={{ display: "flex", flexDirection: "column", gap: 4 }}>
      {items.map((item) => (
        <Badge
          key={item.vip}
          count={`${item.vip} ${formatVipRoleLabel(item.role, item.applied, item.holding)}`}
          style={{
            backgroundColor: getVipRoleColor(
              item.role,
              item.applied,
              item.holding,
            ),
          }}
        />
      ))}
    </div>
  );
}

export default React.memo(RuntimeVipCards, runtimeVipPropsEqual);
