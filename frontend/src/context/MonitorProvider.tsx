import React, { useMemo } from "react";
import { useQuery } from "@tanstack/react-query";
import { MonitorContext, type MonitorContextValue } from "./MonitorContext";
import type { ServerInfo } from "../types/server";
import type { WorkstationInfo } from "../types/workstation";

export const MonitorProvider: React.FC<{ children: React.ReactNode }> = ({
  children,
}) => {
  const {
    isPending: isServerPending,
    error: serverError,
    data: serverData,
  } = useQuery({
    queryKey: ["serverData"],
    queryFn: () => fetch("/api/servers").then((res) => res.json()),
    refetchInterval: 5000,
    refetchIntervalInBackground: false,
  });

  const {
    isPending: isWorkstationPending,
    error: workstationError,
    data: workstationData,
  } = useQuery({
    queryKey: ["workstationData"],
    queryFn: () => fetch("/api/workstations").then((res) => res.json()),
    refetchInterval: 5000,
    refetchIntervalInBackground: false,
  });

  const value: MonitorContextValue = useMemo(() => {
    const servers = (serverData?.servers ?? []) as ServerInfo[];
    const workstations = (
      (workstationData?.workstations ?? []) as WorkstationInfo[]
    )
      .slice()
      .sort((a, b) => a.name.localeCompare(b.name, "zh-CN"));

    return {
      servers,
      isServerPending,
      serverError: serverError ?? null,

      workstations,
      isWorkstationPending,
      workstationError: workstationError ?? null,
    };
  }, [
    serverData,
    workstationData,
    isServerPending,
    isWorkstationPending,
    serverError,
    workstationError,
  ]);

  return (
    <MonitorContext.Provider value={value}>{children}</MonitorContext.Provider>
  );
};
