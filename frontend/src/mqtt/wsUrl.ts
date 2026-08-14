// MQTT WebSocket 地址：
// dev 走 vite 代理（/mqtt → ws://localhost:8083/mqtt，见 vite.config.ts），
// prod 直连同主机的 EMQX WS 端口；可用 VITE_MQTT_WS_URL 覆盖
export function mqttWsUrl(): string {
  const override = import.meta.env.VITE_MQTT_WS_URL;
  if (override) {
    return override;
  }
  const protocol = window.location.protocol === "https:" ? "wss" : "ws";
  return `${protocol}://${window.location.hostname}:8083/mqtt`;
}
