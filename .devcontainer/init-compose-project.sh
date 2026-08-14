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

# 获取宿主机 Docker socket 所属组的 GID（DooD：容器内 docker 组与宿主机对齐）
if [[ -S /var/run/docker.sock ]]; then
	DOCKER_GID=$(stat -c '%g' /var/run/docker.sock)
else
	DOCKER_GID=$(getent group docker 2>/dev/null | cut -d: -f3)
fi
DOCKER_GID=${DOCKER_GID:-999}

# 创建 .env 文件（在 .devcontainer 目录下）
ENV_FILE="${SCRIPT_DIR}/.env"
echo "COMPOSE_PROJECT_NAME=${PROJECT_NAME}" >"${ENV_FILE}"
echo "USER=${USER_NAME}" >>"${ENV_FILE}"
echo "UID=${USER_ID}" >>"${ENV_FILE}"
echo "DOCKER_GID=${DOCKER_GID}" >>"${ENV_FILE}"

echo "Docker Compose project name set to: ${PROJECT_NAME}"
