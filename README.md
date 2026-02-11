# greenseer

## Getting started

1. 在vscode或者cursor中打开项目文件夹
2. ctrl+p输入`>Dev Container: Rebuild Container`，开始构建开发容器
3. ctrl+p输入`>Dev Container: Reopen Folder`可以重新打开容器

## detail

### structure

```mermaid
graph TD
    subgraph 服务器1
        container1 <--> dockerd1
        container2 <--> dockerd1
        container3 <--> dockerd1
        subgraph Agent1
            crow1[curl]
            grpc1[grpc]
        end
        dockerd1 <-->|HTTP请求| crow1[curl]
    end

    subgraph 服务器2
        container4 <--> dockerd2
        container5 <--> dockerd2
        container6 <--> dockerd2
        subgraph Agent2
            crow2[curl]
            grpc2[grpc]
        end
        dockerd2 <-->|HTTP请求| crow2[curl]
    end

    grpc1 <-->|上报状态/执行指令/grpc| grpc_backend
    grpc2 <-->|上报状态/执行指令/grpc| grpc_backend

    subgraph BackendService
        crow_backend[CROW]
        grpc_backend[grpc]
    end

    BackendService <-->|MongoDB C++ SDK| MongoDB[(MongoDB)]
    WebUI[Web前端] <-- 托管React静态资源 --> crow_backend
    crow_backend <-->|HTTP访问| Browser
```

### devcontainer

- `devcontainer`的开发容器环境保证所有人的开发环境一致。
- 目前开发镜像通过 `.devcontainer/docker-compose.yml` 构建。
- 当前开发镜像包含 `grpc`、`mongocxx` 的相关开发环境。
- `grpc` 和 `mongocxx` 的开发包都是在 `ubuntu:22.04` 的基础镜像上构建编译对应源码而来。

## local dev and test

### 前端

```shell
cd frontend
npm run dev
```

现在开发模式会将`http://localhost:8080/api`的请求转发到`http://localhost:3000/api`，方便测试。

### RobotManager

由`backend`构建而来。

```shell
./bin/RobotManager --port=8080 --mongodb_uri=mongodb://10.0.0.10:27017/?replicaSet=rs0
```

mongodb的地址替换为真实地址，测试时可以本地起一个mongodb的容器。

### AgentNode

由`agent`构建而来。

```shell
./bin/AgentNode --port=50051
```

### More

- RobotManager和Frontend在开发容器中启动
- AgentNode需要在宿主机启动，或者开发容器挂载`/var/run/docker.sock`

## deploy

### docker compose command

- 创建和启动容器

```shell
docker compose up -d --remove-orphans
```

### RobotManager And AgentNode

- RobotManager

```shell
docker compose up -d --remove-orphans robot-manager
```

- AgentNode

```shell
docker compose up -d --remove-orphans robot-manager
```
