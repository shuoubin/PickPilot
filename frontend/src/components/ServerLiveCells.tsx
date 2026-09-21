import React from "react";
import { useLiveServerState } from "../mqtt/serverReportStore";
import { formatProgressPercent } from "../utils/format";
import UsageProgress, { PercentBar } from "./UsageProgress";

// 服务器资源列单元格：按服务器单独订阅实时状态，仅对应服务器状态变化
// 时重渲染。页面主体不订阅高频资源帧（cpu 每 3s/台），一台服务器的
// 上报变化不会带动整页/整表刷新
export const CpuUsageCell: React.FC<{ serverId: string }> = ({ serverId }) => {
  const usage = useLiveServerState(serverId)?.cpuUsage;
  return usage == null ? (
    <>-</>
  ) : (
    <PercentBar percent={formatProgressPercent(usage)} />
  );
};

export const MemoryUsageCell: React.FC<{ serverId: string }> = ({
  serverId,
}) => {
  const live = useLiveServerState(serverId);
  return (
    <UsageProgress
      used={live?.memoryUsedBytes}
      total={live?.memoryTotalBytes}
    />
  );
};

export const DiskUsageCell: React.FC<{ serverId: string }> = ({ serverId }) => {
  const live = useLiveServerState(serverId);
  return (
    <UsageProgress used={live?.diskUsedBytes} total={live?.diskTotalBytes} />
  );
};
