# trunk-ignore-all(trivy/DS002)
# trunk-ignore-all(trivy/DS026)
# trunk-ignore-all(checkov/CKV_DOCKER_2)
# trunk-ignore-all(checkov/CKV_DOCKER_3)
FROM registry.jihulab.com/yincheng/greenseer/base:dev as base
FROM registry.jihulab.com/yincheng/greenseer/base:ubuntu_22.04

# 避免时区交互提示
ENV DEBIAN_FRONTEND=noninteractive

WORKDIR /agent

COPY --from=base /lib/x86_64-linux-gnu /lib/x86_64-linux-gnu

COPY bin/AgentNode ./bin/AgentNode

# 声明端口
EXPOSE 50051
ENTRYPOINT ["./bin/AgentNode"]