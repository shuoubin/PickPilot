import React, { useEffect } from "react";
import { AuthCookieMissingError, getCurrentUser } from "../api/authApi";
import { useAuth } from "../context/AuthContext";
import { greenseer } from "../proto/greenseer.js";
import { reportWsUrl } from "./backendWsUrl";
import { applyPush } from "./serverReportStore";

// 登录后连接后端 WebSocket（/api/ws/reports），退出登录/卸载时关闭。
// 连接后接收后端推送的 ServerStatusPush（proto3 JSON 文本帧）并喂给
// serverReportStore。认证靠登录接口种的 HttpOnly cookie，浏览器握手时
// 自动携带。断线按退避重连：5s 起步、翻倍、30s 封顶，连接成功后重置。
// WS 非主动关闭时先调 /api/auth/me 校验会话：
//   - 401：全局 unauthorizedHandler 触发登出；
//   - cookie 缺失（浏览器重开后 session cookie 丢失）：/me 已补种，
//     立即重连一次验证；连续两次缺失（如浏览器禁 cookie）则登出，
//     避免静默无限重试下服务器状态全部显示离线；
//   - 其他失败（网络抖动）：继续按退避重连。
const INITIAL_RETRY_MS = 5_000;
const MAX_RETRY_MS = 30_000;

export const ReportWsProvider: React.FC<{ children: React.ReactNode }> = ({
  children,
}) => {
  const { user, logout } = useAuth();

  useEffect(() => {
    if (!user) {
      return;
    }

    let ws: WebSocket | null = null;
    let closedByUser = false;
    let retryMs = INITIAL_RETRY_MS;
    let retryTimer: number | undefined;
    let lastCloseWasCookieMissing = false;

    const connect = () => {
      ws = new WebSocket(reportWsUrl());
      ws.onopen = () => {
        retryMs = INITIAL_RETRY_MS;
        lastCloseWasCookieMissing = false;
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
        try {
          await getCurrentUser({ throwOnCookieMissing: true });
        } catch (error) {
          if (error instanceof AuthCookieMissingError) {
            // /me 已在响应里补种 cookie：立即重连验证一次
            if (lastCloseWasCookieMissing) {
              console.info("ReportWs auth cookie still missing, logout");
              logout();
              return;
            }
            lastCloseWasCookieMissing = true;
            console.info("ReportWs auth cookie missing, reconnecting");
            connect();
          } else {
            // 401 已由全局 unauthorizedHandler 登出；网络抖动继续退避重连
            console.info("ReportWs session check failed, keep retrying");
            retryTimer = window.setTimeout(connect, retryMs);
            retryMs = Math.min(retryMs * 2, MAX_RETRY_MS);
          }
          return;
        }
        lastCloseWasCookieMissing = false;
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
  }, [user, logout]);

  return <>{children}</>;
};
