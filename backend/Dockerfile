# trunk-ignore-all(trivy/DS002)
# trunk-ignore-all(trivy/DS026)
# trunk-ignore-all(checkov/CKV_DOCKER_2)
# trunk-ignore-all(checkov/CKV_DOCKER_3)
FROM registry.jihulab.com/yincheng/greenseer/base:ubuntu_22.04

# 避免时区交互提示
ENV DEBIAN_FRONTEND=noninteractive

WORKDIR /app

COPY /usr/local/mongocxx/lib /usr/local/mongocxx/lib
COPY bin/RobotManager ./bin/RobotManager
COPY public ./public
ENV LD_LIBRARY_PATH=/usr/local/mongocxx/lib:$LD_LIBRARY_PATH

# 声明端口
EXPOSE 8080
ENTRYPOINT ["./bin/RobotManager"]