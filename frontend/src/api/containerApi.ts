import type {
  DefaultContainerRequest,
  DefaultContainerResponse,
} from "../types/container";
import { postJsonOrEmpty } from "./client";

// 容器操作命令：backend 转 MQTT（VIP 主题路由）下发 agent 执行 docker，
// 成功后返回 204（空响应体归一化为 {}）
export const startContainer = (
  request: DefaultContainerRequest,
): Promise<DefaultContainerResponse> =>
  postJsonOrEmpty("/api/workstation/container/start", request, {
    fallbackMessage: "启动容器失败",
  });

export const stopContainer = (
  request: DefaultContainerRequest,
): Promise<DefaultContainerResponse> =>
  postJsonOrEmpty("/api/workstation/container/stop", request, {
    fallbackMessage: "停止容器失败",
  });

export const restartContainer = (
  request: DefaultContainerRequest,
): Promise<DefaultContainerResponse> =>
  postJsonOrEmpty("/api/workstation/container/restart", request, {
    fallbackMessage: "重启容器失败",
  });

export const removeContainer = (
  request: DefaultContainerRequest,
): Promise<DefaultContainerResponse> =>
  postJsonOrEmpty("/api/workstation/container/remove", request, {
    fallbackMessage: "删除容器失败",
  });
