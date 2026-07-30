import React, { useMemo } from "react";
import { useQuery } from "@tanstack/react-query";
import { getSites } from "../api/MonitorAPI";
import { MonitorContext, type MonitorContextValue } from "./MonitorContext";
import type { ServerInfo } from "../types/server";
import type { WorkstationInfo } from "../types/workstation";
import { serverDataQueryOptions } from "../queries/serverDataQuery";

const SERVER_REFETCH_INTERVAL_MS = 5000;

export const MonitorProvider: React.FC<{ children: React.ReactNode }> = ({
  children,
}) => {
  const {
    isPending: isServerPending,
    error: serverError,
    data: serverData,
  } = useQuery({
    ...serverDataQueryOptions,
    refetchInterval: SERVER_REFETCH_INTERVAL_MS,
    refetchIntervalInBackground: false,
  });

  const {
    isPending: isWorkstationPending,
    error: workstationError,
    data: workstationData,
  } = useQuery({
    queryKey: ["workstationData"],
    queryFn: () => fetch("/api/workstations").then((res) => res.json()),
    refetchInterval: SERVER_REFETCH_INTERVAL_MS,
    refetchIntervalInBackground: false,
  });

  const { data: sitesData } = useQuery({
    queryKey: ["sites"],
    queryFn: getSites,
  });

  const value: MonitorContextValue = useMemo(() => {
    const siteNameById = new Map(
      (sitesData?.sites ?? []).map((site) => [site.id, site.site_name]),
    );
    const servers = ((serverData?.servers ?? []) as ServerInfo[]).map(
      (server) => ({
        ...server,
        site_name: server.site_id
          ? (siteNameById.get(server.site_id) ?? server.site_name)
          : server.site_name,
      }),
    );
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
    sitesData,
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
