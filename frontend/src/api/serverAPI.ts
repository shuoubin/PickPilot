import type {
  CreateServerRequest,
  CreateServerResponse,
  DeleteServerRequest,
  DeleteServerResponse,
  GetServerResponse,
  ListServerVersionsRequest,
  ListServerVersionsResponse,
  PullServerVersionRequest,
  PullServerVersionResponse,
  ServerSleepRequest,
  ServerSleepResponse,
  ServerWakeRequest,
  ServerWakeResponse,
  UpdateServerSettingsRequest,
  UpdateServerSettingsResponse,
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

async function parseMessageResponse<T extends { message?: string }>(
  response: Response,
  fallback: string,
): Promise<T> {
  const data = (await response.json()) as T;
  if (!response.ok) {
    throw new Error(data.message || fallback);
  }
  return data;
}

export const getServerVersions = async (
  request: ListServerVersionsRequest,
): Promise<ListServerVersionsResponse> => {
  const response = await fetchWithAuth("/api/server/versions", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(request),
  });
  return parseMessageResponse<ListServerVersionsResponse>(
    response,
    "获取镜像版本列表失败",
  );
};

export const pullServerVersion = async (
  request: PullServerVersionRequest,
): Promise<PullServerVersionResponse> => {
  const response = await fetchWithAuth("/api/server/versions/pull", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(request),
  });
  return parseMessageResponse<PullServerVersionResponse>(
    response,
    "拉取镜像失败",
  );
};

export const updateServerSettings = async (
  request: UpdateServerSettingsRequest,
): Promise<UpdateServerSettingsResponse> => {
  const response = await fetchWithAuth("/api/server/settings", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(request),
  });
  return parseMessageResponse<UpdateServerSettingsResponse>(
    response,
    "保存服务器设置失败",
  );
};

export const sleepServer = async (
  request: ServerSleepRequest,
): Promise<ServerSleepResponse> => {
  const response = await fetchWithAuth("/api/server/sleep", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(request),
  });
  return parseMessageResponse<ServerSleepResponse>(response, "休眠失败");
};

export const wakeServer = async (
  request: ServerWakeRequest,
): Promise<ServerWakeResponse> => {
  const response = await fetchWithAuth("/api/server/wake", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(request),
  });
  return parseMessageResponse<ServerWakeResponse>(response, "唤醒失败");
};
