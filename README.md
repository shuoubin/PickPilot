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

使用 Dev Container 统一开发环境（镜像含 gRPC、mongocxx、Node，基于 Ubuntu 22.04）：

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

| 组件         | 命令                                                                                                                              | 说明                                      |
| ------------ | --------------------------------------------------------------------------------------------------------------------------------- | ----------------------------------------- |
| 前端         | `cd frontend && npm run dev`                                                                                                      | Vite `:3000`，`/api` 代理到 `:8080`       |
| RobotManager | `./bin/RobotManager --port=8080 --mongodb_uri=... --necessi_host_path=/data/necessi --necessi_container_path=/workspaces/necessi` | 开发容器内                                |
| AgentNode    | `./bin/AgentNode --port=50051 --necessi_data_path=/data/necessi/data --necessi_models_path=/data/necessi/models`                  | 宿主机运行，或挂载 `/var/run/docker.sock` |

MongoDB 连接串替换为真实地址；本地可起 mongo 容器测试。完整 flag 列表见 `./bin/RobotManager --help` 与 `./bin/AgentNode --help`。

## 部署

复制 [`.env.example`](.env.example) 为 `.env` 后，选择一种 Compose 组合：

| 场景                   | 命令                                                                                     |
| ---------------------- | ---------------------------------------------------------------------------------------- |
| 仅应用（外部 MongoDB） | `docker compose -f compose.yml up -d --remove-orphans`                                   |
| 应用 + bundled MongoDB | `docker compose -f compose.yml -f compose.mongodb.yml up -d --remove-orphans`            |
| 应用 + Nginx LB        | `docker compose -f compose.yml -f compose.nginx.yml --profile lb up -d --remove-orphans` |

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
    RM --> MongoDB[(MongoDB)]
    RM -->|gRPC| AN[AgentNode]
    AN -->|Docker Socket| Docker[Docker / necessi 容器]
    RM -->|HTTP 代理| Watchdog[necessi watchdog]
```

- **RobotManager**：HTTP API、MongoDB 持久化、gRPC 客户端，托管 React 静态资源
- **AgentNode**：每台服务器一个，管理 Docker 容器、VIP 上报、磁盘清理
- **工位**：通过 `vip`/`vport` 直连 Agent（详见 Wiki [高可用与VIP](https://jihulab.com/yincheng/greenseer/-/wikis/架构说明/高可用与VIP)）
