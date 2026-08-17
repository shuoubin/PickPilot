#!/bin/bash
# ── rare-packages.sh — MongoDB 稀有包 COLOR/DEPTH 软链接 ──
# 通过 source 引入, 依赖变量: MONGO_URI RARE_CATEGORIES CUTOFF LINK_DIR SITE_ID RARE_DEPTH_WS_NAME
set -euo pipefail

FILTER_LINKED=0
FILTER_SKIPPED=0

RARE_DEPTH_WS_NAME="${RARE_DEPTH_WS_NAME-}"

# shellcheck disable=SC2001
RARE_JSON=$(echo "${RARE_CATEGORIES}" | sed 's/,/","/g')
PAIRS_FILE=$(mktemp -t nas-pairs.XXXXXX.jsonl)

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
echo "[rare-packages] Found ${TOTAL} unique (workstation, timestamp) pairs"

if [[ ${TOTAL} -eq 0 ]]; then
	echo "[rare-packages] No rare packages in window, nothing to link"
	rm -f "${PAIRS_FILE}"
	return 0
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

while read -r line; do
	[[ -z ${line} ]] && continue

	WS_ID=$(echo "${line}" | jq -r '.ws')
	TS=$(echo "${line}" | jq -r '.ts')
	[[ ${WS_ID} == "null" || -z ${WS_ID} ]] && continue
	[[ ${TS} == "null" || -z ${TS} ]] && continue

	WS_NAME=$(lookup_ws_name "${WS_ID}")
	if [[ -z ${WS_NAME} || ${WS_NAME} == "null" ]]; then
		echo "[rare-packages] WARNING: workstation ${WS_ID} not found, skipping"
		FILTER_SKIPPED=$((FILTER_SKIPPED + 2))
		continue
	fi

	DATE="${TS:0:10}"
	HOUR="${TS:11:2}"
	SRC_BASE="/data/necessi/data/${WS_NAME}"
	DST_BASE="${LINK_DIR}/${SITE_ID}/${WS_NAME}/${DATE}/${HOUR}"

	for img_type in COLOR DEPTH; do
		# 留空回传所有工位; 支持逗号分隔多个工位
		if [[ ${img_type} == "DEPTH" && -n ${RARE_DEPTH_WS_NAME} && ",${RARE_DEPTH_WS_NAME}," != *",${WS_NAME},"* ]]; then
			FILTER_SKIPPED=$((FILTER_SKIPPED + 1))
			continue
		fi
		[[ ${img_type} == "COLOR" ]] && ext="jpg" || ext="png"
		fname="${img_type,,}_img_${TS}.${ext}"
		src="${SRC_BASE}/${img_type}/${DATE}/${HOUR}/${fname}"

		if [[ -f ${src} ]]; then
			mkdir -p "${DST_BASE}/${img_type}"
			ln -sf "${src}" "${DST_BASE}/${img_type}/${fname}"
			FILTER_LINKED=$((FILTER_LINKED + 1))
		else
			FILTER_SKIPPED=$((FILTER_SKIPPED + 1))
		fi
	done
done <"${PAIRS_FILE}"

rm -f "${PAIRS_FILE}"
