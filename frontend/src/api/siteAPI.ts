import type {
  CreateSiteRequest,
  CreateSiteResponse,
  DeleteSiteRequest,
  DeleteSiteResponse,
  GetSiteResponse,
  UpdateSiteRequest,
  UpdateSiteResponse,
} from "../types/site";
import { fetchWithAuth } from "./authStorage";

export const getSites = async (): Promise<GetSiteResponse> => {
  const response = await fetchWithAuth("/api/sites");
  if (!response.ok) {
    throw new Error("获取场地列表失败");
  }
  return response.json() as Promise<GetSiteResponse>;
};

export const createSite = async (
  request: CreateSiteRequest,
): Promise<CreateSiteResponse> => {
  const response = await fetchWithAuth("/api/site", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(request),
  });
  const data = (await response.json()) as CreateSiteResponse;
  if (!response.ok) {
    throw new Error(data.message || "创建场地失败");
  }
  return data;
};

export const updateSite = async (
  request: UpdateSiteRequest,
): Promise<UpdateSiteResponse> => {
  const response = await fetchWithAuth("/api/site/update", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(request),
  });
  const data = (await response.json()) as UpdateSiteResponse;
  if (!response.ok) {
    throw new Error(data.message || "更新场地失败");
  }
  return data;
};

export const deleteSite = async (
  request: DeleteSiteRequest,
): Promise<DeleteSiteResponse> => {
  const response = await fetchWithAuth("/api/site/delete", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(request),
  });
  const data = (await response.json()) as DeleteSiteResponse;
  if (!response.ok) {
    throw new Error(data.message || "删除场地失败");
  }
  return data;
};
