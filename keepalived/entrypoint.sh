#!/usr/bin/env bash
set -euo pipefail
mkdir -p /etc/keepalived /run/agent-vip/active
if [[ ! -f /etc/keepalived/keepalived.conf ]]; then
	echo "keepalived.conf not found; waiting for Agent to apply VIP config"
	sleep infinity
fi
# Unclean stops (docker kill, host reboot, agent stop) can leave a stale pidfile;
# keepalived then refuses to start with "daemon is already running".
rm -rf /run/keepalived.pid /var/run/keepalived.pid
exec keepalived --dont-fork --log-console
