import type {
  UpdateNecessiRequest,
  UpdateNecessiResponse,
} from "../types/updateVersion";
import { postJson } from "./client";

// 版本更新：backend 经 MQTT update_necessi（VIP 主题路由）下发 agent 编排
// （停旧→删旧→建新→启动）
export const updateNecessi = (
  request: UpdateNecessiRequest,
): Promise<UpdateNecessiResponse> =>
  postJson("/api/necessi/deploy", request, { fallbackMessage: "更新失败" });
