import { useQuery } from "@tanstack/react-query";
import { queryKeys } from "../api/queryKeys";
import { getSites } from "../api/siteApi";
import type { SiteInfo } from "../types/site";

// 数据未就绪时返回稳定的空数组，避免每次渲染产生新数组身份
const EMPTY_SITES: SiteInfo[] = [];

export function useSiteOptions(): SiteInfo[] {
  const { data } = useQuery({ queryKey: queryKeys.sites, queryFn: getSites });
  return data?.sites ?? EMPTY_SITES;
}
