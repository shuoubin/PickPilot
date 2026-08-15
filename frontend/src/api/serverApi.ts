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
import { getJson, postJson } from "./client";

export const getServers = (): Promise<GetServerResponse> =>
  getJson("/api/servers", { fallbackMessage: "获取服务器列表失败" });

export const createServer = (
  request: CreateServerRequest,
): Promise<CreateServerResponse> =>
  postJson("/api/server", request, { fallbackMessage: "创建服务器失败" });

export const deleteServer = async (
  request: DeleteServerRequest,
): Promise<DeleteServerResponse> => {
  return (
    (await postJson<DeleteServerResponse>("/api/server/delete", request, {
      fallbackMessage: "删除服务器失败",
      emptyBodyOk: true,
    })) ?? {}
  );
};

export const getServerVersions = (
  request: ListServerVersionsRequest,
): Promise<ListServerVersionsResponse> =>
  postJson("/api/server/versions", request, {
    fallbackMessage: "获取镜像版本列表失败",
  });

export const pullServerVersion = (
  request: PullServerVersionRequest,
): Promise<PullServerVersionResponse> =>
  postJson("/api/server/versions/pull", request, {
    fallbackMessage: "拉取镜像失败",
  });

export const updateServerSettings = (
  request: UpdateServerSettingsRequest,
): Promise<UpdateServerSettingsResponse> =>
  postJson("/api/server/settings", request, {
    fallbackMessage: "保存服务器设置失败",
  });

export const sleepServer = (
  request: ServerSleepRequest,
): Promise<ServerSleepResponse> =>
  postJson("/api/server/sleep", request, { fallbackMessage: "休眠失败" });

export const wakeServer = (
  request: ServerWakeRequest,
): Promise<ServerWakeResponse> =>
  postJson("/api/server/wake", request, { fallbackMessage: "唤醒失败" });
