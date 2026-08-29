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
      // ws:true 让 /api/ws/* 的 WebSocket 升级请求也转发到后端
      "/api": {
        target: "http://localhost:8080",
        changeOrigin: true,
        ws: true,
      },
    },
  },
  build: {
    outDir: "../public/",
  },
});
