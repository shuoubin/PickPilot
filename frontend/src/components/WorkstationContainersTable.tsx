import React, { useMemo, useSyncExternalStore } from "react";
import type { TableProps } from "antd";
import {
  getContainerViewsSnapshot,
  subscribe,
} from "../mqtt/serverReportStore";
import type { ContainerInfo } from "../types/container";
import type { WorkstationInfo } from "../types/workstation";
import WorkstationTable from "./WorkstationTable";

interface WorkstationContainersTableProps {
  workstations: WorkstationInfo[];
  size?: TableProps<WorkstationInfo>["size"];
  showSiteAndVip?: boolean;
  pagination?: TableProps<WorkstationInfo>["pagination"];
  rowSelection?: TableProps<WorkstationInfo>["rowSelection"];
}

// 工位表 + 容器视图订阅：视图由后端按 site 每 5s 推送、值变化才更新。
// 订阅收敛在组件内部（展开行/孤儿区），容器视图变化只刷新这两个表格，
// 不再带动服务器主表重渲染
const WorkstationContainersTable: React.FC<WorkstationContainersTableProps> = ({
  workstations,
  ...tableProps
}) => {
  const views = useSyncExternalStore(subscribe, getContainerViewsSnapshot);
  const containers = useMemo<ContainerInfo[]>(() => {
    const result: ContainerInfo[] = [];
    for (const ws of workstations) {
      const view = views.get(ws.site_id)?.get(ws.workstation_id);
      if (view && view.containerName) {
        result.push({
          name: view.containerName,
          status: view.containerStatus,
          cpuPercent: view.containerCpuPercent,
          memoryUsedBytes: view.containerMemoryUsedBytes,
          memoryLimitBytes: view.containerMemoryLimitBytes,
        });
      }
    }
    return result;
  }, [views, workstations]);

  return (
    <WorkstationTable
      workstations={workstations}
      containers={containers}
      {...tableProps}
    />
  );
};

export default WorkstationContainersTable;
