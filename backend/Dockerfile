# trunk-ignore-all(trivy/DS002)
# trunk-ignore-all(trivy/DS026)
# trunk-ignore-all(checkov/CKV_DOCKER_2)
# trunk-ignore-all(checkov/CKV_DOCKER_3)
ARG BUILDER_IMAGE=registry.jihulab.com/yincheng/greenseer/robot-manager-builder
ARG BUILDER_VERSION=1.0.0
FROM ${BUILDER_IMAGE}:${BUILDER_VERSION}

# 避免时区交互提示
ENV DEBIAN_FRONTEND=noninteractive

WORKDIR /app

COPY bin/RobotManager ./bin/RobotManager
COPY public ./public
COPY configs ./configs


# 声明端口
EXPOSE 8080
ENTRYPOINT ["./bin/RobotManager"]