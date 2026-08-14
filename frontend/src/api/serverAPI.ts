import type {
  CreateServerRequest,
  CreateServerResponse,
  DeleteServerRequest,
  DeleteServerResponse,
  GetServerResponse,
} from "../types/server";
import { fetchWithAuth } from "./authStorage";

export const getServers = async (): Promise<GetServerResponse> => {
  const response = await fetchWithAuth("/api/servers");
  if (!response.ok) {
    throw new Error("获取服务器列表失败");
  }
  return response.json() as Promise<GetServerResponse>;
};

export const createServer = async (
  request: CreateServerRequest,
): Promise<CreateServerResponse> => {
  const response = await fetchWithAuth("/api/server", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(request),
  });
  const data = (await response.json()) as CreateServerResponse;
  if (!response.ok) {
    throw new Error(data.message || "创建服务器失败");
  }
  return data;
};

export const deleteServer = async (
  request: DeleteServerRequest,
): Promise<DeleteServerResponse> => {
  const response = await fetchWithAuth("/api/server/delete", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(request),
  });
  if (!response.ok) {
    const data = (await response.json()) as DeleteServerResponse;
    throw new Error(data.message || "删除服务器失败");
  }
  return {};
};
