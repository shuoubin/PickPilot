# trunk-ignore-all(trivy/DS002)
# trunk-ignore-all(trivy/DS026)
# trunk-ignore-all(checkov/CKV_DOCKER_2)
# trunk-ignore-all(checkov/CKV_DOCKER_3)
FROM registry.jihulab.com/yincheng/greenseer/base:ubuntu_22.04

# 避免时区交互提示
ENV DEBIAN_FRONTEND=noninteractive

WORKDIR /app

# 安装 libcurl4 依赖
# trunk-ignore(hadolint/DL3008)
RUN apt-get update && apt-get install -y --no-install-recommends \
    libcurl4 \
    && apt-get clean \
    && rm -rf /var/lib/apt/lists/*

COPY bin/AgentNode ./bin/AgentNode

# 声明端口
EXPOSE 50051
ENTRYPOINT ["./bin/AgentNode"]