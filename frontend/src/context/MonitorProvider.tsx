import React, { useMemo } from "react";
import { useQuery } from "@tanstack/react-query";
import { getSites } from "../api/MonitorAPI";
import { fetchWithAuth } from "../api/authStorage";
import { useAuth } from "./AuthContext";
import { MonitorContext, type MonitorContextValue } from "./MonitorContext";
import type { ServerInfo } from "../types/server";
import type { WorkstationInfo } from "../types/workstation";
import { UserRole } from "../types/user";
import { serverDataQueryOptions } from "../queries/serverDataQuery";

const SERVER_REFETCH_INTERVAL_MS = 5000;

export const MonitorProvider: React.FC<{ children: React.ReactNode }> = ({
  children,
}) => {
  const { user } = useAuth();

  const {
    isPending: isServerPending,
    error: serverError,
    data: serverData,
  } = useQuery({
    ...serverDataQueryOptions,
    refetchInterval: SERVER_REFETCH_INTERVAL_MS,
    refetchIntervalInBackground: false,
    enabled: user != null,
  });

  const {
    isPending: isWorkstationPending,
    error: workstationError,
    data: workstationData,
  } = useQuery({
    queryKey: ["workstationData"],
    queryFn: () => fetchWithAuth("/api/workstations").then((res) => res.json()),
    refetchInterval: SERVER_REFETCH_INTERVAL_MS,
    refetchIntervalInBackground: false,
    enabled: user != null,
  });

  const { data: sitesData } = useQuery({
    queryKey: ["sites"],
    queryFn: getSites,
    enabled: user != null,
  });

  const value: MonitorContextValue = useMemo(() => {
    const siteNameById = new Map(
      (sitesData?.sites ?? []).map((site) => [site.id, site.site_name]),
    );

    const siteFilter =
      user?.role === UserRole.SITE && user.site_id ? user.site_id : null;

    const servers = ((serverData?.servers ?? []) as ServerInfo[])
      .filter((server) => !siteFilter || server.site_id === siteFilter)
      .map((server) => ({
        ...server,
        site_name: server.site_id
          ? (siteNameById.get(server.site_id) ?? server.site_name)
          : server.site_name,
      }));

    const workstations = (
      (workstationData?.workstations ?? []) as WorkstationInfo[]
    )
      .filter(
        (workstation) => !siteFilter || workstation.site_id === siteFilter,
      )
      .slice()
      .sort((a, b) => a.name.localeCompare(b.name, "zh-CN"));

    return {
      version: serverData?.version,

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
    user,
  ]);

  return (
    <MonitorContext.Provider value={value}>{children}</MonitorContext.Provider>
  );
};
