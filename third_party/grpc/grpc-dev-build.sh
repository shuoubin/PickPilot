#!/bin/bash

# buildx 构建器
echo "Building grpc development image..."
docker build -t base/grpc-dev:latest -f grpc-dev.Dockerfile .
