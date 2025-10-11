#!/bin/bash

# buildx 构建器
echo "Building mongocxx development image..."
docker build -t registry.jihulab.com/yincheng/greenseer/base:mongocxx-dev -f mongocxx-dev.Dockerfile .
