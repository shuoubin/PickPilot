import type {
  CreateSiteRequest,
  CreateSiteResponse,
  DeleteSiteRequest,
  DeleteSiteResponse,
  GetSiteResponse,
  UpdateSiteRequest,
  UpdateSiteResponse,
} from "../types/site";
import { getJson, postJson } from "./client";

export const getSites = (): Promise<GetSiteResponse> =>
  getJson("/api/sites", { fallbackMessage: "获取场地列表失败" });

export const createSite = (
  request: CreateSiteRequest,
): Promise<CreateSiteResponse> =>
  postJson("/api/site", request, { fallbackMessage: "创建场地失败" });

export const updateSite = (
  request: UpdateSiteRequest,
): Promise<UpdateSiteResponse> =>
  postJson("/api/site/update", request, { fallbackMessage: "更新场地失败" });

export const deleteSite = (
  request: DeleteSiteRequest,
): Promise<DeleteSiteResponse> =>
  postJson("/api/site/delete", request, { fallbackMessage: "删除场地失败" });
