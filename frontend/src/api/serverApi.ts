import type {
  CreateServerRequest,
  CreateServerResponse,
  DeleteServerRequest,
  DeleteServerResponse,
  GetAgentConfigResponse,
  GetServerResponse,
  ListAgentVersionsResponse,
  ListServerVersionsRequest,
  ListServerVersionsResponse,
  PullServerVersionRequest,
  PullServerVersionResponse,
  ServerSleepRequest,
  ServerSleepResponse,
  ServerWakeRequest,
  ServerWakeResponse,
  UpdateAgentRequest,
  UpdateAgentResponse,
  UpdateServerSettingsRequest,
  UpdateServerSettingsResponse,
} from "../types/server";
import { getJson, postJson, postJsonOrEmpty } from "./client";

export const getServers = (): Promise<GetServerResponse> =>
  getJson("/api/servers", { fallbackMessage: "获取服务器列表失败" });

export const createServer = (
  request: CreateServerRequest,
): Promise<CreateServerResponse> =>
  postJson("/api/server", request, { fallbackMessage: "创建服务器失败" });

export const deleteServer = (
  request: DeleteServerRequest,
): Promise<DeleteServerResponse> =>
  postJsonOrEmpty("/api/server/delete", request, {
    fallbackMessage: "删除服务器失败",
  });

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

// agent 自更新：远程 registry tag + 该服务器本地镜像的合并版本列表
// （本地分组支持预置镜像/离线更新）
export const getAgentVersions = (
  serverId: string,
): Promise<ListAgentVersionsResponse> =>
  postJson(
    "/api/server/agent/versions",
    { id: serverId },
    {
      fallbackMessage: "获取Agent版本列表失败",
    },
  );

// agent 自更新：overrides 为启动参数覆盖（留空数组 = 新容器继承旧配置）；
// backend 经 MQTT update_agent 下发，agent 拉新镜像后自替换，期间短暂离线
export const updateAgent = (
  request: UpdateAgentRequest,
): Promise<UpdateAgentResponse> =>
  postJson("/api/server/agent/update", request, {
    fallbackMessage: "更新Agent失败",
  });

// 查询 agent 当前启动配置（更新弹窗预填；agent 离线时失败）
export const getAgentCurrentConfig = (request: {
  id: string;
}): Promise<GetAgentConfigResponse> =>
  postJson("/api/server/agent/current-config", request, {
    fallbackMessage: "获取agent当前配置失败",
  });
