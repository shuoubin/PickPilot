#!/bin/bash
set -euo pipefail

SYNC_INTERVAL_MINUTES="${SYNC_INTERVAL_MINUTES:-60}"
SITE_ID="${SITE_ID:-unknown}"
NAS_USER="${NAS_USER:-unknown}"
NAS_HOST="${NAS_HOST:-10.0.0.2}"
NAS_PATH="${NAS_PATH:-/volume1/SimulationFolder/site_data}"

trap 'echo "[agent-nas-sync] Shutting down..."; exit 0' SIGTERM SIGINT

echo "═════════════════════════════════════════════════"
echo " agent-nas-sync started"
echo " site      : ${SITE_ID}"
echo " target    : ${NAS_USER}@${NAS_HOST}:${NAS_PATH}"
echo " interval  : ${SYNC_INTERVAL_MINUTES} min"
echo "═════════════════════════════════════════════════"

# 等待 VPN 就绪
echo "[agent-nas-sync] Waiting for VPN (ppp0)..."
while ! ip link show ppp0 >/dev/null 2>&1; do
	sleep 5
done
while ! ip addr show ppp0 | grep -q 'inet '; do
	sleep 2
done
echo "[agent-nas-sync] VPN ready, starting sync loop"

while true; do
	echo
	NOW=$(TZ=CST-8 date '+%Y-%m-%d %H:%M:%S CST')
	echo "=== Sync started at ${NOW} ==="
	/app/sync.sh || true
	echo "=== Sync finished, sleeping ${SYNC_INTERVAL_MINUTES}m ==="

	# 1 秒粒度 sleep，响应 SIGTERM
	SECS=$((SYNC_INTERVAL_MINUTES * 60))
	for ((i = 0; i < SECS; i++)); do
		sleep 1
	done
done
