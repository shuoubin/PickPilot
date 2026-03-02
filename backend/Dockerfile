# trunk-ignore-all(trivy/DS002)
# trunk-ignore-all(trivy/DS026)
# trunk-ignore-all(checkov/CKV_DOCKER_2)
# trunk-ignore-all(checkov/CKV_DOCKER_3)
FROM registry.jihulab.com/yincheng/greenseer/base:dev AS dev
FROM registry.jihulab.com/yincheng/greenseer/base:ubuntu_22.04

# 避免时区交互提示
ENV DEBIAN_FRONTEND=noninteractive

# 安装 libssl3 依赖
# trunk-ignore(hadolint/DL3008)
RUN apt-get update && apt-get install -y --no-install-recommends \
    libssl3 \
    && apt-get clean \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app

# 从已有的镜像中拷贝编译好的文件
COPY --from=dev /usr/local/mongocxx/lib /usr/local/mongocxx/lib
COPY bin/RobotManager ./bin/RobotManager
COPY public ./public
COPY configs ./configs

# 设置环境变量
ENV LD_LIBRARY_PATH=/usr/local/mongocxx/lib:$LD_LIBRARY_PATH

# 声明端口
EXPOSE 8080
ENTRYPOINT ["./bin/RobotManager"]