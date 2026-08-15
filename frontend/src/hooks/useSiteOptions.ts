import { useQuery } from "@tanstack/react-query";
import { queryKeys } from "../api/queryKeys";
import { getSites } from "../api/siteApi";
import type { SiteInfo } from "../types/site";

export function useSiteOptions(): SiteInfo[] {
  const { data } = useQuery({ queryKey: queryKeys.sites, queryFn: getSites });
  return data?.sites ?? [];
}
