FROM ubuntu:22.04

# 避免时区交互提示
ENV DEBIAN_FRONTEND=noninteractive

WORKDIR /agent

COPY bin/AgentNode ./bin/AgentNode

# 声明端口
EXPOSE 50051
ENTRYPOINT ["./bin/AgentNode"]