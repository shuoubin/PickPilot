import React, { useMemo } from "react";
import { useQuery } from "@tanstack/react-query";
import { MonitorContext, type MonitorContextValue } from "./MonitorContext";
import type { ServerInfo } from "../types/server";
import type { WorkstationInfo } from "../types/workstation";
import type { ContainerInfo } from "../types/container";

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
  });

  const {
    isPending: isWorkstationPending,
    error: workstationError,
    data: workstationData,
  } = useQuery({
    queryKey: ["workstationData"],
    queryFn: () => fetch("/api/workstations").then((res) => res.json()),
  });

  const {
    isPending: isContainerPending,
    error: containerError,
    data: containerData,
  } = useQuery({
    queryKey: ["containerData"],
    queryFn: () => fetch("/api/containers").then((res) => res.json()),
    refetchInterval: 5000,
  });

  const value: MonitorContextValue = useMemo(() => {
    const servers = (serverData?.servers ?? []) as ServerInfo[];
    const workstations = (workstationData?.workstations ??
      []) as WorkstationInfo[];
    const containers = (containerData?.containers ?? []) as ContainerInfo[];

    const serverOptions = servers.map((s) => ({ id: s.id, name: s.name }));
    const workstationOptions = workstations.map((w) => ({
      id: w.id,
      name: w.name,
    }));

    return {
      servers,
      isServerPending,
      serverError: serverError ?? null,
      serverOptions,

      workstations,
      isWorkstationPending,
      workstationError: workstationError ?? null,
      workstationOptions,

      containers,
      isContainerPending,
      containerError: containerError ?? null,
    };
  }, [
    serverData,
    workstationData,
    containerData,
    isServerPending,
    isWorkstationPending,
    isContainerPending,
    serverError,
    workstationError,
    containerError,
  ]);

  return (
    <MonitorContext.Provider value={value}>{children}</MonitorContext.Provider>
  );
};
