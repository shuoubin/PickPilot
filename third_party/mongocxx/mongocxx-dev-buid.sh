#!/bin/bash

# buildx 构建器
echo "Building mongocxx development image..."
docker build -t base/mongocxx-dev:latest -f mongocxx-dev.Dockerfile .
