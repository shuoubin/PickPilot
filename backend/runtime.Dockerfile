# ⚠️ 修改此文件后，请务必手动在本地执行 docker/(docker compose) build 并 push 推送新镜像，随后手动去 .gitlab-ci.yml 中升级 RUNTIME_VERSION 号
# trunk-ignore-all(trivy/DS-0002)
# trunk-ignore-all(trivy/DS-0026)
# trunk-ignore-all(checkov/CKV_DOCKER_2)
# trunk-ignore-all(checkov/CKV_DOCKER_3)
FROM registry.jihulab.com/yincheng/greenseer/base:dev AS dev
FROM registry.jihulab.com/yincheng/greenseer/base:ubuntu_22.04

# 避免时区交互提示
ENV DEBIAN_FRONTEND=noninteractive

# 安装运行期依赖：OpenSSL、libcurl、paho-mqtt（RobotManager 链接 CURL 与 paho，见 backend/CMakeLists.txt）
# trunk-ignore(hadolint/DL3008)
RUN sed -i 's|archive.ubuntu.com|mirrors.ustc.edu.cn|g' /etc/apt/sources.list && \
    apt-get update && apt-get install -y --no-install-recommends \
    tzdata \
    ca-certificates \
    libssl3 \
    libcurl4 \
    libpaho-mqttpp3-1=1.2.0-2 \
    libpaho-mqtt1.3=1.3.9-1build1 \
    && apt-get clean \
    && rm -rf /var/lib/apt/lists/*

COPY --from=dev /usr/local/mongocxx/lib /usr/local/mongocxx/lib

# 设置环境变量
ENV LD_LIBRARY_PATH=/usr/local/mongocxx/lib:$LD_LIBRARY_PATH
