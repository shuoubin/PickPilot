// 后端 WebSocket 地址（与 HTTP 同端口，同源）：
// dev 走 vite 代理（/api → http://localhost:8080，需 ws:true），
// prod 由 crow 直接托管前端（:8080）同源直连；可用 VITE_REPORT_WS_URL 覆盖。
// 认证：登录接口种的 HttpOnly cookie 由浏览器自动携带，无需显式传 token。
export function reportWsUrl(): string {
  const override = import.meta.env.VITE_REPORT_WS_URL;
  if (override) {
    return override;
  }
  const protocol = window.location.protocol === "https:" ? "wss" : "ws";
  return `${protocol}://${window.location.host}/api/ws/reports`;
}
