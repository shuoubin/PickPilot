# trunk-ignore-all(trivy/DS-0002): xl2tpd requires root for L2TP tunnel + pppd operations
# trunk-ignore-all(checkov/CKV_DOCKER_3): xl2tpd requires root for L2TP tunnel + pppd operations
FROM ubuntu:22.04

ENV DEBIAN_FRONTEND=noninteractive

# hadolint ignore=DL3008
RUN sed -i 's|archive.ubuntu.com|mirrors.ustc.edu.cn|g' /etc/apt/sources.list \
    && apt-get update && apt-get install -y --no-install-recommends \
    xl2tpd=1.3.16-1* \
    ppp=2.4.9-1+1* \
    iproute2=5.15.0-1* \
    iputils-ping=3:20211215-1* \
    && apt-get clean \
    && rm -rf /var/lib/apt/lists/*

# Create xl2tpd run directory (not created automatically on some systems)
RUN mkdir -p /var/run/xl2tpd

COPY entrypoint.sh /app/entrypoint.sh
COPY xl2tpd.conf.template /etc/xl2tpd/xl2tpd.conf.template
COPY options.l2tpd.template /etc/ppp/options.l2tpd.template

RUN chmod +x /app/entrypoint.sh

HEALTHCHECK --interval=60s --timeout=10s --start-period=30s --retries=3 \
  CMD pgrep xl2tpd || exit 1

ENTRYPOINT ["/app/entrypoint.sh"]
