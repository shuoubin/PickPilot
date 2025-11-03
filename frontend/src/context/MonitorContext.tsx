import React, { createContext } from "react";
import type { ServerInfo } from "../types/server";
import type { WorkstationInfo } from "../types/workstation";

export interface MonitorData {
  servers?: ServerInfo[];
  workstations?: WorkstationInfo[];
}

export interface MonitorAction {
  type: "UPDATE_SERVERS" | "UPDATE_WORKSTATIONS";
  servers?: ServerInfo[];
  workstations?: WorkstationInfo[];
}

export const initialMonitorData: MonitorData = {
  servers: [],
  workstations: [],
};

export const MonitorContext = createContext<MonitorData>(initialMonitorData);

export const MonitorDispatchContext = createContext<
  React.ActionDispatch<[action: MonitorAction]>
>(() => {
  throw new Error(
    "MonitorDispatchContext must be used within a MonitorDispatchProvider",
  );
});
