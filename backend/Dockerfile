# trunk-ignore-all(trivy/DS002)
# trunk-ignore-all(trivy/DS026)
# trunk-ignore-all(checkov/CKV_DOCKER_2)
# trunk-ignore-all(checkov/CKV_DOCKER_3)
FROM ubuntu:22.04

# 避免时区交互提示
ENV DEBIAN_FRONTEND=noninteractive

WORKDIR /app

COPY bin/RobotManager ./bin/RobotManager
COPY public ./public

# 声明端口
EXPOSE 8080
ENTRYPOINT ["./bin/RobotManager"]