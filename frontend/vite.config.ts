import { defineConfig } from "vite";
import react from "@vitejs/plugin-react";

// https://vite.dev/config/
export default defineConfig({
  plugins: [react()],
  base: "public/",
  server: {
    host: true,
    port: 3000,
    proxy: {
      "/api": {
        target: "http://localhost:8080",
        changeOrigin: true,
      },
      // MQTT over WebSocket：dev 时转发到本地 broker 的 WS 端口
      "/mqtt": {
        target: "ws://localhost:8083",
        ws: true,
      },
    },
  },
  build: {
    outDir: "../public/",
  },
});
