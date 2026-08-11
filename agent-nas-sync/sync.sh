#!/bin/bash
# ═══════════════════════════════════════════════════════
# agent-nas-sync — 图片同步到办公室 NAS
# 策略: 遍历 filters/ 目录 → 各 filter 建立软链接 → 一次 rsync -L
# ═══════════════════════════════════════════════════════
set -euo pipefail

# ── 环境变量 ──
MONGO_URI="${MONGO_URI:-mongodb://127.0.0.1:27017/}"
RARE_CATEGORIES="${RARE_CATEGORIES:-bubble_box,mail,object_round,object_broken,object_irregular,debris,object_special}"
RARE_DEPTH_WS_NAME="${RARE_DEPTH_WS_NAME-}"
SYNC_LOOKBACK_HOURS="${SYNC_LOOKBACK_HOURS:-1}"
NAS_HOST="${NAS_HOST:-10.0.0.2}"
NAS_PATH="${NAS_PATH:-/volume1/SimulationFolder/site_data}"
SSH_OPTS="ssh -o StrictHostKeyChecking=no -o ConnectTimeout=10 -o PasswordAuthentication=no -o IdentitiesOnly=yes -i /root/.ssh/id_ed25519"

: "${SITE_ID:?Missing SITE_ID}"
: "${NAS_USER:?Missing NAS_USER}"

echo "[nas-sync] site=${SITE_ID} nas=${NAS_USER}@${NAS_HOST}:${NAS_PATH}"
echo "[nas-sync] lookback=${SYNC_LOOKBACK_HOURS}h"

# ── 公共设置 ──
CUTOFF=$(TZ=CST-8 date -d "${SYNC_LOOKBACK_HOURS} hours ago" '+%Y-%m-%d_%H:%M:%S')
LINK_DIR=$(mktemp -d -t nas-sync.XXXXXX)
trap 'rm -rf ${LINK_DIR}' EXIT

echo "[nas-sync] cutoff=${CUTOFF}"

# ── 遍历 filters ──
FILTER_DIR="$(dirname "$0")/filters"
TOTAL_LINKED=0

for filter in "${FILTER_DIR}"/*.sh; do
	[[ -f ${filter} ]] || continue
	name="$(basename "${filter}")"
	echo "[nas-sync] Filter: ${name}"
	FILTER_LINKED=0
	FILTER_SKIPPED=0
	# shellcheck source=/dev/null
	source "${filter}" || echo "[nas-sync] Filter ${name} failed, continuing"
	TOTAL_LINKED=$((TOTAL_LINKED + FILTER_LINKED))
	echo "[nas-sync]   ${FILTER_LINKED} linked, ${FILTER_SKIPPED} skipped"
done

# ── rsync ──
if [[ ${TOTAL_LINKED} -gt 0 ]]; then
	echo "[nas-sync] Starting rsync (${TOTAL_LINKED} files)..."
	rsync -avzL --stats \
		-e "${SSH_OPTS}" \
		"${LINK_DIR}/" \
		"${NAS_USER}@${NAS_HOST}:${NAS_PATH}/"
	echo "[nas-sync] rsync completed"
else
	echo "[nas-sync] Nothing to sync"
fi
