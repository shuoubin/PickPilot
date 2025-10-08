#!/bin/bash

echo "Setting up development environment..."

# 安装前端依赖
echo "Installing frontend dependencies..."
cd /workspace/frontend
if [ -f "package.json" ]; then
    npm install
else
    echo "No frontend package.json found, skipping frontend setup"
fi

# 安装 Git LFS 并初始化
echo "Installing Git LFS..."
git lfs install

/workspace/trunk install