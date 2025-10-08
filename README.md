# greenseer

## Getting started

`devcontainer`的开发容器环境保证所有人的开发环境一致。

目前devcontainer通过 `.devcontainer/docker-compose.yml` 构建开发镜像。

当前开发镜像包含 `grpc`、`mongocxx` 的相关开发环境。

`grpc` 和 `mongocxx` 的开发包都是在 `ubuntu:22.04` 的基础镜像上构建编译对应源码而来。

在 `devcontainer` 构建时会拷贝预编译的预编译开发包。

`docker compose up`: 创建和启动容器
