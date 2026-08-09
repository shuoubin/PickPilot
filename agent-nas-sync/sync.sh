#!/bin/bash
# ═══════════════════════════════════════════════════════
# agent-nas-sync — 稀有包裹图片同步到办公室 NAS
# 策略: mongosh 聚合 → 软链接汇总 → 一次 rsync -L
# ═══════════════════════════════════════════════════════
set -euo pipefail

# ── 环境变量 ──
MONGO_URI="${MONGO_URI:-mongodb://127.0.0.1:27017/}"
RARE_CATEGORIES="${RARE_CATEGORIES:-bubble_box,mail,object_round,object_broken,object_irregular,debris,object_special}"
SYNC_LOOKBACK_HOURS="${SYNC_LOOKBACK_HOURS:-1}"
NAS_HOST="${NAS_HOST:-10.0.0.2}"
NAS_PATH="${NAS_PATH:-/volume1/SimulationFolder/site_data}"
SSH_OPTS="ssh -o StrictHostKeyChecking=no -o ConnectTimeout=10 -o PasswordAuthentication=no -o IdentitiesOnly=yes -i /root/.ssh/id_ed25519"

: "${SITE_ID:?Missing SITE_ID}"
: "${NAS_USER:?Missing NAS_USER}"

echo "[nas-sync] site=${SITE_ID} nas=${NAS_USER}@${NAS_HOST}:${NAS_PATH}"
echo "[nas-sync] categories=${RARE_CATEGORIES} lookback=${SYNC_LOOKBACK_HOURS}h"

# ── 阶段 1: MongoDB 查询 ──
# shellcheck disable=SC2001
RARE_JSON=$(echo "${RARE_CATEGORIES}" | sed 's/,/","/g')
CUTOFF=$(TZ=CST-8 date -d "${SYNC_LOOKBACK_HOURS} hours ago" '+%Y-%m-%d_%H:%M:%S')

# 工作目录（trap 自动清理）
LINK_DIR=$(mktemp -d -t nas-sync.XXXXXX)
PAIRS_FILE=$(mktemp -t nas-pairs.XXXXXX.jsonl)
# shellcheck disable=SC2064
trap "rm -rf ${LINK_DIR} ${PAIRS_FILE}" EXIT

echo "[nas-sync] Querying since ${CUTOFF}..."

mongosh "${MONGO_URI}" --quiet --eval "
  db.getSiblingDB('necessi').packages_info_items.aggregate([
    { \$match: {
        label: { \$in: [\"${RARE_JSON}\"] },
        timestamp: { \$gte: \"${CUTOFF}\" }
    }},
    { \$group: {
        _id: { ws: '\$workstation_id', ts: '\$timestamp' }
    }}
  ]).forEach(doc => print(JSON.stringify(doc._id)));
" | sort -u >"${PAIRS_FILE}"

TOTAL=$(wc -l <"${PAIRS_FILE}")
echo "[nas-sync] Found ${TOTAL} unique (workstation, timestamp) pairs"

if [[ ${TOTAL} -eq 0 ]]; then
	echo "[nas-sync] Nothing to sync"
	exit 0
fi

# ── workstation name 缓存 ──
declare -A WS_CACHE
lookup_ws_name() {
	local id=$1
	[[ -n ${WS_CACHE[${id}]-} ]] || WS_CACHE[${id}]=$(mongosh "${MONGO_URI}" --quiet --eval "
	    const doc = db.getSiblingDB('necessi').workstation_info.findOne(
	      { _id: ObjectId('${id}') }, { name: 1 }
	    );
	    if (doc) print(doc.name);
	  ")
	echo "${WS_CACHE[${id}]}"
}

# ── 阶段 2: 建立软链接 ──
LINKED=0
SKIPPED=0

while read -r line; do
	[[ -z ${line} ]] && continue

	WS_ID=$(echo "${line}" | jq -r '.ws')
	TS=$(echo "${line}" | jq -r '.ts')
	[[ ${WS_ID} == "null" || -z ${WS_ID} ]] && continue
	[[ ${TS} == "null" || -z ${TS} ]] && continue

	WS_NAME=$(lookup_ws_name "${WS_ID}")
	if [[ -z ${WS_NAME} || ${WS_NAME} == "null" ]]; then
		echo "[nas-sync] WARNING: workstation ${WS_ID} not found, skipping"
		SKIPPED=$((SKIPPED + 2))
		continue
	fi

	DATE="${TS:0:10}"
	HOUR="${TS:11:2}"
	SRC_BASE="/data/necessi/data/${WS_NAME}"
	DST_BASE="${LINK_DIR}/${SITE_ID}/${WS_NAME}/${DATE}/${HOUR}"

	for img_type in COLOR DEPTH; do
		[[ ${img_type} == "COLOR" ]] && ext="jpg" || ext="png"
		fname="${img_type,,}_img_${TS}.${ext}"
		src="${SRC_BASE}/${img_type}/${DATE}/${HOUR}/${fname}"

		if [[ -f ${src} ]]; then
			mkdir -p "${DST_BASE}/${img_type}"
			ln -sf "${src}" "${DST_BASE}/${img_type}/${fname}"
			LINKED=$((LINKED + 1))
		else
			SKIPPED=$((SKIPPED + 1))
		fi
	done
done <"${PAIRS_FILE}"

echo "[nas-sync] Links: ${LINKED} created, ${SKIPPED} skipped"

# ── 阶段 3: rsync ──
if [[ ${LINKED} -gt 0 ]]; then
	echo "[nas-sync] Starting rsync (${LINKED} files)..."
	rsync -avzL --stats \
		-e "${SSH_OPTS}" \
		"${LINK_DIR}/" \
		"${NAS_USER}@${NAS_HOST}:${NAS_PATH}/"
	echo "[nas-sync] rsync completed"
fi
