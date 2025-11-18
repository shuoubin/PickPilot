#!/bin/bash
# 初始化脚本：为每个用户设置独立的 Docker Compose 项目名称
# 这个脚本在 devcontainer 启动前执行，确保不同用户使用不同的项目名称

# 获取脚本所在目录（.devcontainer 目录）
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

# 获取用户名和UID
USER_NAME=${USER:-user}
USER_ID=${UID:-1000}

# 设置项目名称
PROJECT_NAME="greenseer-dev-${USER_NAME}-${USER_ID}"

# 创建 .env 文件（在 .devcontainer 目录下）
ENV_FILE="${SCRIPT_DIR}/.env"
echo "COMPOSE_PROJECT_NAME=${PROJECT_NAME}" >"${ENV_FILE}"
echo "USER=${USER_NAME}" >>"${ENV_FILE}"
echo "UID=${USER_ID}" >>"${ENV_FILE}"

echo "Docker Compose project name set to: ${PROJECT_NAME}"
