import React, { createContext } from "react";
import type { ServerInfo } from "../types/server";
import type { WorkstationInfo } from "../types/workstation";

export interface MonitorContextValue {
  // 服务器数据
  servers: ServerInfo[];
  isServerPending: boolean;
  serverError: Error | null;

  // 工位数据
  workstations: WorkstationInfo[];
  isWorkstationPending: boolean;
  workstationError: Error | null;
}

export const MonitorContext = createContext<MonitorContextValue | null>(null);

export const useMonitor = () => {
  const context = React.useContext(MonitorContext);
  if (context == null) {
    throw new Error("useMonitor must be used within a MonitorProvider");
  }
  return context;
};
