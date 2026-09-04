# greenseer

necessi 机械臂分拣系统的多服务器集中管控平台：统一管理多台服务器上的 necessi 工位，提供容器编排、模型下发与生产数据查询。

## 文档

完整说明见 [Greenseer Wiki](https://jihulab.com/yincheng/greenseer/-/wikis/home)。

| 类型     | Wiki 入口                                                                                  |
| -------- | ------------------------------------------------------------------------------------------ |
| 快速开始 | [本地开发与联调](https://jihulab.com/yincheng/greenseer/-/wikis/快速开始/home)             |
| 架构说明 | [系统架构](https://jihulab.com/yincheng/greenseer/-/wikis/架构说明/home)                   |
| 参考手册 | [API · 环境变量 · 目录结构](https://jihulab.com/yincheng/greenseer/-/wikis/参考手册/home)  |
| 运维发布 | [Compose · CI/CD · 发版 SOP](https://jihulab.com/yincheng/greenseer/-/wikis/运维发布/home) |
| 规划演进 | [功能状态 · 技术债 · MR](https://jihulab.com/yincheng/greenseer/-/wikis/规划演进/home)     |

## 快速开始

使用 Dev Container 统一开发环境（镜像含 protobuf、mongocxx、Node，基于 Ubuntu 22.04）：

1. 在 VS Code / Cursor 中打开项目
2. `Ctrl+P` → `>Dev Container: Rebuild Container`
3. `Ctrl+P` → `>Dev Container: Reopen Folder`

## 本地开发与联调

### 构建

```shell
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -- -j$(nproc)
cd frontend && npm ci && npm run build
```

产物：`bin/RobotManager`、`bin/AgentNode`、`public/`。

### 启动

| 组件         | 命令                                                                                                            | 说明                                      |
| ------------ | --------------------------------------------------------------------------------------------------------------- | ----------------------------------------- |
| 前端         | `cd frontend && npm run dev`                                                                                    | Vite `:3000`，`/api` 代理到 `:8080`       |
| RobotManager | `./bin/RobotManager --port=8080 --mongodb_uri=...`                                                              | 开发容器内                                |
| AgentNode    | `./bin/AgentNode --mqtt_broker_host=127.0.0.1 --mqtt_broker_port=1883 --agent_ip=<server_ip> --mongodb_uri=...` | 宿主机运行，或挂载 `/var/run/docker.sock` |

MongoDB 连接串替换为真实地址；本地可起 mongo 容器测试。完整 flag 列表见 `./bin/RobotManager --help` 与 `./bin/AgentNode --help`。

## 部署

复制 [`.env.example`](.env.example) 为 `.env` 后，选择一种 Compose 组合：

| 场景                   | 命令                                                   |
| ---------------------- | ------------------------------------------------------ |
| 仅应用（外部 MongoDB） | `docker compose -f compose.yml up -d --remove-orphans` |

单独启停服务：

```shell
docker compose up -d --remove-orphans robot-manager
docker compose up -d --remove-orphans agent-node
```

环境变量与 CI/CD 详见 Wiki [运维发布](https://jihulab.com/yincheng/greenseer/-/wikis/运维发布/home)。Compose 部署时，`.env` 中的大写变量由 `compose.yml` 插值为各服务的 CLI flag。

## 架构概览

```mermaid
flowchart TB
    Browser[浏览器] -->|HTTP /api| RM[RobotManager]
    Browser -->|MQTT over WebSocket| Broker[MQTT Broker]
    RM --> MongoDB[(MongoDB)]
    RM -->|MQTT 命令| Broker
    Broker -->|MQTT 命令| AN[AgentNode]
    AN -->|状态上报| Broker
    AN -->|工位数据| MongoDB
    AN -->|Docker Socket| Docker[Docker / necessi 容器]
```

- **RobotManager**：HTTP API（站点/服务器/工位/容器命令）、MongoDB 持久化、MQTT 客户端，托管 React 静态资源
- **AgentNode**：每台服务器一个，管理 Docker 容器、VIP 上报、磁盘清理；工位创建/删除等数据库操作由 agent 本地读写 MongoDB 完成
- **MQTT 命令路由**（agent/backend/frontend 三方契约，定义见 `common/mqtt/topic_util.hpp`）：
  - `/greenseer/v1/<site_id>/server/<server_id>/request|response` — 主机级命令（版本管理、VIP 配置、休眠/唤醒）与创建工位命令，由对应 server 的 agent 订阅执行
  - `/greenseer/v1/<site_id>/server/<workstation_id>/request|response` — 工位/容器命令（工位删除、容器 create/start/stop/restart/remove、更新 necessi），由当前托管该工位（keepalived 实际持有其 VIP）的 agent 订阅执行
  - `/greenseer/v1/<site_id>/server/<server_id>/report/<kind>` — agent 状态上报（status/cpu/memory/disk，retained），前端经 WebSocket 直连 Broker 订阅（admin 全局 `/greenseer/v1/+/server/+/report/+`，站点用户按 `site_id` 过滤）
- **工位**：通过 `vip`/`vport` 直连 Agent（详见 Wiki [高可用与VIP](https://jihulab.com/yincheng/greenseer/-/wikis/架构说明/高可用与VIP)）；necessi watchdog 是工位容器内的 `watchdog_node`（HTTP 服务，`backend_port` 默认 18010），随工位经 VIP 直连访问，不再由 RobotManager HTTP 代理
