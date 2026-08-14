import React, { useEffect } from "react";
import mqtt from "mqtt";
import { useAuth } from "../context/AuthContext";
import { applyMessage } from "./serverReportStore";
import { mqttWsUrl } from "./wsUrl";

// 登录后连接 EMQX（WebSocket），按角色订阅服务器状态话题，退出登录时断开。
// mqtt.js 断线自动重连；retained 消息让页面打开即拿到最新状态。
export const MqttProvider: React.FC<{ children: React.ReactNode }> = ({
  children,
}) => {
  const { user, isAdmin } = useAuth();

  useEffect(() => {
    if (!user) {
      return;
    }
    if (!isAdmin && !user.site_id) {
      console.warn("MqttProvider: site user without site_id, skip subscribe");
      return;
    }

    const topic = isAdmin
      ? "/greenseer/v1/+/server/+/report/+"
      : `/greenseer/v1/${user.site_id ?? ""}/server/+/report/+`;

    const client = mqtt.connect(mqttWsUrl());
    client.on("connect", () => {
      client.subscribe(topic);
    });
    client.on("message", (receivedTopic, payload) => {
      applyMessage(receivedTopic, payload);
    });

    return () => {
      client.end(true);
    };
  }, [user, isAdmin]);

  return <>{children}</>;
};
