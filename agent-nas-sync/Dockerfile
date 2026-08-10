# trunk-ignore-all(trivy/DS-0002)
# trunk-ignore-all(checkov/CKV_DOCKER_3)
FROM registry.jihulab.com/yincheng/greenseer/node:22-alpine

# hadolint ignore=DL3016,DL3018
RUN sed -i 's|dl-cdn.alpinelinux.org|mirrors.ustc.edu.cn|g' /etc/apk/repositories \
    && apk add --no-cache rsync bash jq openssh-client coreutils \
    && npm install -g mongosh \
    && rm -rf /root/.npm

COPY sync.sh /app/sync.sh
COPY entrypoint.sh /app/entrypoint.sh
COPY filters/ /app/filters/
RUN chmod +x /app/*.sh

HEALTHCHECK --interval=120s --timeout=10s --start-period=10s --retries=2 \
  CMD pgrep -f /app/entrypoint.sh || exit 1

ENTRYPOINT ["/app/entrypoint.sh"]
