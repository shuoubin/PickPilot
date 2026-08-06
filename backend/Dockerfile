# trunk-ignore-all(trivy/DS-0002)
# trunk-ignore-all(trivy/DS-0026)
# trunk-ignore-all(checkov/CKV_DOCKER_2)
# trunk-ignore-all(checkov/CKV_DOCKER_3)
ARG RUNTIME_IMAGE=registry.jihulab.com/yincheng/greenseer/robot-manager-runtime
ARG RUNTIME_VERSION=1.2.1
FROM ${RUNTIME_IMAGE}:${RUNTIME_VERSION}

# 避免时区交互提示
ENV DEBIAN_FRONTEND=noninteractive

WORKDIR /app

COPY bin/RobotManager ./bin/RobotManager
COPY public ./public
COPY configs ./configs


# 声明端口
EXPOSE 8080 50051
ENTRYPOINT ["./bin/RobotManager"]