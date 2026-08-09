#!/bin/bash
set -euo pipefail

# ═══════════════════════════════════════════════════════
# agent-vpn — L2TP VPN 客户端容器
# 支持: 配置化连接 / 断线检测 / 自动重连(指数退避)
# ═══════════════════════════════════════════════════════

# ── 环境变量默认值 ──
VPN_CONN_NAME="${VPN_CONN_NAME:-office}"
PING_TARGET="${PING_TARGET:-10.0.0.2}"
PING_INTERVAL="${PING_INTERVAL:-60}"
RECONNECT_INITIAL_S="${RECONNECT_INITIAL_S:-5}"
RECONNECT_MAX_S="${RECONNECT_MAX_S:-300}"

# ── 校验必填变量 ──
: "${VPN_SERVER:?Missing VPN_SERVER}"
: "${VPN_USERNAME:?Missing VPN_USERNAME}"
: "${VPN_PASSWORD:?Missing VPN_PASSWORD}"

RENDERED_CONF="/etc/xl2tpd/xl2tpd.conf"
RENDERED_OPT="/etc/ppp/options.l2tpd"
PIDFILE="/var/run/xl2tpd.pid"

# ── 渲染配置模板 ──
render_configs() {
	sed -e "s/__VPN_CONN_NAME__/${VPN_CONN_NAME}/g" \
		-e "s/__VPN_SERVER__/${VPN_SERVER}/g" \
		-e "s/__VPN_USERNAME__/${VPN_USERNAME}/g" \
		/etc/xl2tpd/xl2tpd.conf.template >"${RENDERED_CONF}"

	sed -e "s/__VPN_USERNAME__/${VPN_USERNAME}/g" \
		-e "s/__VPN_PASSWORD__/${VPN_PASSWORD}/g" \
		/etc/ppp/options.l2tpd.template >"${RENDERED_OPT}"
}

# ── 启动 xl2tpd 守护进程 ──
start_xl2tpd() {
	if [[ -f ${PIDFILE} ]]; then
		kill "$(cat "${PIDFILE}")" 2>/dev/null || true
		rm -f "${PIDFILE}"
	fi
	mkdir -p /var/run/xl2tpd
	# 清理残留 FIFO，避免写入阻塞（旧容器重启场景）
	rm -f /var/run/xl2tpd/l2tp-control
	xl2tpd -D &
	sleep 2
}

# ── 清理连接 ──
cleanup_connection() {
	# 只有 xl2tpd 在跑时才写控制管道，否则写入无读者的 FIFO 会阻塞
	if pgrep -x xl2tpd >/dev/null; then
		echo "d ${VPN_CONN_NAME}" >/var/run/xl2tpd/l2tp-control 2>/dev/null || true
		pkill -f "pppd.*${VPN_CONN_NAME}" 2>/dev/null || true
		sleep 1
	fi
}

# ── 发起 L2TP 连接 ──
dial() {
	echo "[agent-vpn] Dialing: server=${VPN_SERVER}"
	cleanup_connection
	if ! pgrep -x xl2tpd >/dev/null; then
		start_xl2tpd
	fi
	echo "c ${VPN_CONN_NAME}" >/var/run/xl2tpd/l2tp-control
}

# ── 等待 ppp0 出现 ──
wait_for_ppp() {
	local elapsed=0
	while [[ ${elapsed} -lt 30 ]]; do
		if ip link show ppp0 >/dev/null 2>&1 && ip addr show ppp0 | grep -q 'inet '; then
			echo "[agent-vpn] ppp0 is up"
			# 添加到目标网段的路由
			local target_net
			target_net=$(echo "${PING_TARGET}" | sed -E 's/\.[0-9]+$/.0\/24/')
			ip route replace "${target_net}" dev ppp0 2>/dev/null || ip route add "${target_net}" dev ppp0 2>/dev/null || true
			return 0
		fi
		sleep 1
		elapsed=$((elapsed + 1))
	done
	return 1
}

# ── 可中断的 sleep（1 秒粒度，响应 SIGTERM）──
interruptible_sleep() {
	local secs="$1"
	local i
	for ((i = 0; i < secs; i++)); do
		sleep 1
	done
}

# ═══════════════════════════════════════════════════════
# 主流程
# ═══════════════════════════════════════════════════════

trap 'echo "[agent-vpn] Shutting down..."; cleanup_connection; exit 0' SIGTERM SIGINT

echo "[agent-vpn] Starting: server=${VPN_SERVER} target=${PING_TARGET}"

render_configs

# 首次连接（重试 3 次，应对 xl2tpd/pppd 时序竞态）
for attempt in 1 2 3; do
	echo "[agent-vpn] Connecting (attempt ${attempt}/3)..."
	dial
	# shellcheck disable=SC2310
	if wait_for_ppp; then
		echo "[agent-vpn] Connected"
		break
	fi
	interruptible_sleep 3
done

# ── 保活 + 重连（指数退避）──
reconnect_delay="${RECONNECT_INITIAL_S}"

while true; do
	interruptible_sleep "${PING_INTERVAL}"

	if ip link show ppp0 >/dev/null 2>&1; then
		reconnect_delay="${RECONNECT_INITIAL_S}"
		continue
	fi

	echo "[agent-vpn] ppp0 down, reconnecting in ${reconnect_delay}s..."
	interruptible_sleep "${reconnect_delay}"

	dial
	# shellcheck disable=SC2310
	if wait_for_ppp; then
		echo "[agent-vpn] Reconnected"
		reconnect_delay="${RECONNECT_INITIAL_S}"
	else
		echo "[agent-vpn] Reconnect failed"
		reconnect_delay=$((reconnect_delay * 2))
		if [[ ${reconnect_delay} -gt ${RECONNECT_MAX_S} ]]; then
			reconnect_delay="${RECONNECT_MAX_S}"
		fi
	fi
done
