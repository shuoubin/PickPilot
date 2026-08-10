#!/bin/bash
# ── ng-back.sh — NG_BACK + ORIGIN_2D 软链接 ──
# 通过 source 引入, 依赖变量: CUTOFF LINK_DIR SITE_ID
set -euo pipefail

FILTER_LINKED=0
FILTER_SKIPPED=0

while IFS= read -r -d '' ng_file; do
	fname="${ng_file##*/}"

	# 提取时间戳: YYYY-MM-DD_HH:MM:SS.mmm
	if [[ ${fname} =~ ([0-9]{4}-[0-9]{2}-[0-9]{2}_[0-9]{2}:[0-9]{2}:[0-9]{2}\.[0-9]{3}) ]]; then
		ts="${BASH_REMATCH[1]}"
	else
		continue
	fi
	[[ ${ts} < ${CUTOFF} ]] && continue

	# 路径: /data/necessi/data/<WS>/NG_BACK/<date>/<hour>/file.jpg
	WS_NAME="${ng_file#/data/necessi/data/}"
	WS_NAME="${WS_NAME%%/*}"
	DATE="${ts:0:10}"
	HOUR="${ts:11:2}"
	DST_BASE="${LINK_DIR}/${SITE_ID}/${WS_NAME}/${DATE}/${HOUR}"
	SRC_BASE="/data/necessi/data/${WS_NAME}"

	# NG_BACK
	mkdir -p "${DST_BASE}/NG_BACK"
	ln -sf "${ng_file}" "${DST_BASE}/NG_BACK/${fname}"
	FILTER_LINKED=$((FILTER_LINKED + 1))

	# ORIGIN_2D (bash glob 按时间戳匹配, 无子进程)
	org_dir="${SRC_BASE}/ORIGIN_2D/${DATE}/${HOUR}"
	org_matched=0
	for org_file in "${org_dir}"/*"${ts}"*; do
		[[ -f ${org_file} ]] || continue
		mkdir -p "${DST_BASE}/ORIGIN_2D"
		ln -sf "${org_file}" "${DST_BASE}/ORIGIN_2D/${org_file##*/}"
		FILTER_LINKED=$((FILTER_LINKED + 1))
		org_matched=$((org_matched + 1))
	done
	[[ ${org_matched} -eq 0 ]] && FILTER_SKIPPED=$((FILTER_SKIPPED + 1))
done < <(find /data/necessi/data/*/NG_BACK/ -name '*.jpg' -type f -print0 2>/dev/null || true)
