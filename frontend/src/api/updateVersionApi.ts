import type {
  QueryAgentUpdateVersionRequest,
  QueryAgentUpdateVersionResponse,
  QueryUpdateVersionRequest,
  QueryUpdateVersionResponse,
  UpdateNecessiRequest,
  UpdateNecessiResponse,
} from "../types/updateVersion";
import { postJson } from "./client";

// 版本更新：backend 经 MQTT update_necessi（VIP 主题路由）下发 agent 编排
// （停旧→删旧→建新→启动），成功后 backend 写云端 update_version 记录
export const updateNecessi = (
  request: UpdateNecessiRequest,
): Promise<UpdateNecessiResponse> =>
  postJson("/api/necessi/deploy", request, { fallbackMessage: "更新失败" });

export const queryUpdateVersions = (
  request: QueryUpdateVersionRequest,
): Promise<QueryUpdateVersionResponse> =>
  postJson("/api/necessi/update-versions", request, {
    fallbackMessage: "查询更新记录失败",
  });

// agent 版本更新记录（necessi.agent_update_version），仅管理员可见
export const queryAgentUpdateVersions = (
  request: QueryAgentUpdateVersionRequest,
): Promise<QueryAgentUpdateVersionResponse> =>
  postJson("/api/server/agent/update-versions", request, {
    fallbackMessage: "查询Agent更新记录失败",
  });
