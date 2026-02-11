import React, { createContext } from "react";
import type { ServerInfo } from "../types/server";
import type { WorkstationInfo } from "../types/workstation";
import type { ContainerInfo } from "../types/container";
import type { ServerOption, WorkstationOption } from "../types/option";

export interface MonitorContextValue {
  // 服务器数据
  servers: ServerInfo[];
  isServerPending: boolean;
  serverError: Error | null;
  serverOptions: ServerOption[];

  // 工位数据
  workstations: WorkstationInfo[];
  isWorkstationPending: boolean;
  workstationError: Error | null;
  workstationOptions: WorkstationOption[];

  // 容器数据
  containers: ContainerInfo[];
  isContainerPending: boolean;
  containerError: Error | null;
}

export const MonitorContext = createContext<MonitorContextValue | null>(null);

export const useMonitor = () => {
  const context = React.useContext(MonitorContext);
  if (context == null) {
    throw new Error("useMonitor must be used within a MonitorProvider");
  }
  return context;
};
