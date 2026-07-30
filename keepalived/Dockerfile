# trunk-ignore-all(trivy/DS-0002)
# trunk-ignore-all(trivy/DS-0026)
# trunk-ignore-all(checkov/CKV_DOCKER_2)
# trunk-ignore-all(checkov/CKV_DOCKER_3)
FROM registry.jihulab.com/yincheng/greenseer/base:ubuntu_22.04

# trunk-ignore(hadolint/DL3008)
RUN apt-get update && apt-get install -y --no-install-recommends keepalived \
    && rm -rf /var/lib/apt/lists/*

ENV AGENT_NODE_VIP_STATE_DIR=/run/agent-vip

COPY agent_vip_notify.sh /usr/local/bin/agent_vip_notify.sh
COPY entrypoint.sh /usr/local/bin/keepalived-entrypoint.sh
RUN chmod +x /usr/local/bin/agent_vip_notify.sh /usr/local/bin/keepalived-entrypoint.sh

ENTRYPOINT ["/usr/local/bin/keepalived-entrypoint.sh"]
