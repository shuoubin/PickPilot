import React, { useEffect } from "react";
import { getCurrentUser } from "../api/authApi";
import { useAuth } from "../context/AuthContext";
import { greenseer } from "../proto/greenseer.js";
import { reportWsUrl } from "./backendWsUrl";
import { applyPush } from "./serverReportStore";

// 登录后连接后端 WebSocket（/api/ws/reports），退出登录/卸载时关闭。
// 连接后接收后端推送的 ServerStatusPush（proto3 JSON 文本帧）并喂给
// serverReportStore。认证靠登录接口种的 HttpOnly cookie，浏览器握手时
// 自动携带。断线按退避重连：5s 起步、翻倍、30s 封顶，连接成功后重置。
// WS 非主动关闭时先调 /api/auth/me 校验会话，失效则停止重连
// （401 由全局 unauthorizedHandler 触发登出）。
const INITIAL_RETRY_MS = 5_000;
const MAX_RETRY_MS = 30_000;

export const ReportWsProvider: React.FC<{ children: React.ReactNode }> = ({
  children,
}) => {
  const { user } = useAuth();

  useEffect(() => {
    if (!user) {
      return;
    }

    let ws: WebSocket | null = null;
    let closedByUser = false;
    let retryMs = INITIAL_RETRY_MS;
    let retryTimer: number | undefined;

    const connect = () => {
      ws = new WebSocket(reportWsUrl());
      ws.onopen = () => {
        retryMs = INITIAL_RETRY_MS;
        console.info("ReportWs connected");
      };
      ws.onmessage = (event) => {
        // 推送帧 = ServerStatusPush 的 proto3 JSON（C++ MessageToJsonString：
        // camelCase 字段名、enum 数字、uint64 字符串，与 pbjs fromObject
        // 的键约定一致）
        try {
          const push = greenseer.ServerStatusPush.fromObject(
            JSON.parse(event.data as string),
          ) as greenseer.ServerStatusPush;
          applyPush(push.topic ?? "", push);
        } catch {
          // 单帧解码失败不影响连接（后端保证正常帧可解析）
          console.warn("ReportWs: bad push frame, ignored");
        }
      };
      ws.onclose = async () => {
        if (closedByUser) {
          return;
        }
        // 会话可能已失效（cookie 过期、他处登出）：先校验再决定是否重连
        try {
          await getCurrentUser();
        } catch {
          console.info("ReportWs session invalid, stop reconnecting");
          return;
        }
        retryTimer = window.setTimeout(connect, retryMs);
        retryMs = Math.min(retryMs * 2, MAX_RETRY_MS);
      };
      ws.onerror = () => {
        // 错误后浏览器会触发 onclose，由它统一处理重连
      };
    };

    connect();

    return () => {
      closedByUser = true;
      if (retryTimer !== undefined) {
        window.clearTimeout(retryTimer);
      }
      ws?.close();
    };
  }, [user]);

  return <>{children}</>;
};
