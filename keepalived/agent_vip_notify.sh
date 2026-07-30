#!/usr/bin/env bash
set -euo pipefail
STATE="${1-}"
VIP="${2-}"
VIP_DIR="${AGENT_NODE_VIP_STATE_DIR:-/run/agent-vip}"
ACTIVE_DIR="${VIP_DIR}/active"
VIPS_FILE="${VIP_DIR}/vips"
VIP_KEY="${VIP//./_}"
VIP_FILE="${ACTIVE_DIR}/${VIP_KEY}"

mkdir -p "${ACTIVE_DIR}"

case "${STATE}" in
MASTER) printf "%s" "${VIP}" >"${VIP_FILE}" ;;
BACKUP | FAULT | STOP) rm -f "${VIP_FILE}" ;;
*)
	echo "Unknown VIP notify state: ${STATE}" >&2
	exit 1
	;;
esac

rebuild_vips_manifest() {
	local vip line f
	: >"${VIPS_FILE}"
	if [[ ! -d ${ACTIVE_DIR} ]]; then
		chmod 0644 "${VIPS_FILE}" 2>/dev/null || true
		return
	fi
	for f in "${ACTIVE_DIR}"/*; do
		[[ -f ${f} ]] || continue
		vip=""
		if IFS= read -r line <"${f}"; then
			vip="${line//[[:space:]]/}"
		fi
		if [[ -z ${vip} ]]; then
			vip="${f##*/}"
			vip="${vip//_/.}"
		fi
		[[ -n ${vip} ]] && printf '%s\n' "${vip}" >>"${VIPS_FILE}"
	done
	if [[ -s ${VIPS_FILE} ]]; then
		sort -u -o "${VIPS_FILE}" "${VIPS_FILE}"
	fi
	chmod 0644 "${VIPS_FILE}"
}

rebuild_vips_manifest
