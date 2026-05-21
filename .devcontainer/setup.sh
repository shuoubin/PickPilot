#!/bin/bash

echo "Setting up development environment..."

# 安装前端依赖
echo "Installing frontend dependencies..."
cd /workspace/frontend || exit
if [[ -f "package.json" ]]; then
	npm install
else
	echo "No frontend package.json found, skipping frontend setup"
fi

echo "Installing GitLab MCP server..."
npm install -g @structured-world/gitlab-mcp --prefix /home/vscode/.local

# 安装 Git LFS 并初始化
echo "Installing Git LFS..."
git lfs install

# 安装 trunk Runtime
echo "Installing trunk Runtime"
if [[ -f "/workspace/trunk" ]] && [[ -d "/workspace/.trunk" ]]; then
	https_proxy=http://10.0.0.12:7890 /workspace/trunk install
else
	echo "No trunk configuration found, skipping trunk setup"
fi
