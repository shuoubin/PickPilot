#!/bin/bash

# 更改模型目录权限
mkdir -p /data/necessi/models
chown 1000:1000 /data/necessi/models

# 启动 keepalived 和 agent-node
docker compose up keepalived agent-node -d
