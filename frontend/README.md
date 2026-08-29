# greenseer 前端

necessi 管控平台的 Web 界面：React 19 + TypeScript + Vite + Ant Design。构建产物输出到 `../public/`，由 RobotManager 托管静态资源；开发时用 Vite 起 dev server。

## 快速开始

```shell
cd frontend
npm ci
npm run dev    # Vite :3000
```

| 命令                | 说明                                                                                                                       |
| ------------------- | -------------------------------------------------------------------------------------------------------------------------- |
| `npm run dev`       | Vite dev server `:3000`，`/api`（含 WebSocket 升级，`ws: true`）代理到 `http://localhost:8080`                             |
| `npm run build`     | `tsc -b` 类型检查 + 打包，产物输出到 `../public/`（`base: public/`）                                                       |
| `npm run lint`      | ESLint                                                                                                                     |
| `npm run proto:gen` | 从 `../protos` 重新生成 `src/proto/greenseer.js` 与类型声明（排除 `*_http.proto`，纳入 `*_status_http.proto` WS 推送消息） |

## 目录结构

| 目录              | 内容                                                              |
| ----------------- | ----------------------------------------------------------------- |
| `src/pages/`      | 页面：登录、站点管理、服务器管理、用户管理                        |
| `src/components/` | 布局与业务组件（工位表格、服务器操作、VIP 卡片等）                |
| `src/api/`        | 按资源拆分的 HTTP API（auth/site/server/workstation）+ 统一请求层 |
| `src/mqtt/`       | MQTT over WebSocket 连接、话题地址、上报状态 store                |
| `src/context/`    | 认证状态（AuthProvider / AuthContext）                            |
| `src/hooks/`      | 通用 hooks（API mutation 封装、站点下拉选项）                     |
| `src/utils/`      | 工位参数自动推导、VIP 校验、格式化、版本比较等                    |
| `src/types/`      | 各资源的 TypeScript 类型                                          |
| `src/proto/`      | `npm run proto:gen` 生成的 protobufjs 绑定，勿手改                |

## 关键机制

- **HTTP API 层**（`src/api/client.ts`）：`fetch` 封装，自动附带 `localStorage` 中 `greenseer_auth_token` 的 Bearer 头；401 触发全局登出；报错优先使用后端返回的 `message`，附兜底文案。
- **认证**（`src/context/`）：`AuthContext` 提供 `isAuthenticated` / `isAdmin` / `site_id`；未登录渲染 `LoginPage`，登录后进入 `AppLayout`。
- **MQTT 实时状态**（`src/mqtt/`）：登录后经 WebSocket 直连 EMQX（`mqtt.js`，断线自动重连，retained 消息保证打开即拿到最新状态）：
  - 地址：dev 走 Vite 代理 `/mqtt`；生产直连同主机的 `:8083/mqtt`（`ws`/`wss` 随页面协议），可用 `VITE_MQTT_WS_URL` 覆盖（`wsUrl.ts`）
  - 订阅：admin 订阅 `/greenseer/v1/+/server/+/report/+`，站点用户订阅 `/greenseer/v1/<site_id>/server/+/report/+`（`MqttProvider.tsx`）
  - 状态：上报消息解析进模块级 store（`useSyncExternalStore`），组件把实时数据覆盖到服务器列表行（`serverReportStore.ts`）
- **Proto**：前端与后端/agent 共享 `../protos` 下的 MQTT 消息定义；改动 proto 后运行 `npm run proto:gen` 再提交生成物。
