#!/bin/bash

# buildx 构建器
echo "Building grpc development image..."
docker build -t registry.jihulab.com/yincheng/greenseer/base:grpc-dev -f grpc-dev.Dockerfile .
