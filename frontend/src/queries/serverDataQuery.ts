import type { GetServerResponse } from "../types/server";
import { fetchServersRaw } from "../api/MonitorAPI";

export const SERVER_DATA_QUERY_KEY = ["serverData"] as const;

export const serverDataQueryFn = async (): Promise<GetServerResponse> => {
  return fetchServersRaw();
};

export const serverDataQueryOptions = {
  queryKey: [...SERVER_DATA_QUERY_KEY],
  queryFn: serverDataQueryFn,
  staleTime: 0,
} as const;
