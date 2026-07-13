#!/usr/bin/env bash
# Issue a Greenseer tunnel client certificate and install deployable files.
#
# Intended USB bundle layout (same directory as this script):
#   generate-certs.sh
#   client.sh
#   certs/
#     ca.crt
#     ca.key
#     ca.srl
#
# Usage:
#   ./client.sh [CLIENT_NAME]
#
# Environment:
#   GREENSEER_CERTS_DIR   Target install dir (default: /opt/greenseer/certs)
#   GREENSEER_CLIENT_NAME Client cert basename (default: agent)
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
CA_DIR="${SCRIPT_DIR}/certs"
GENERATE="${SCRIPT_DIR}/generate-certs.sh"
DEST_DIR="${GREENSEER_CERTS_DIR:-/opt/greenseer/certs}"
CLIENT_NAME="${1:-${GREENSEER_CLIENT_NAME:-agent}}"

usage() {
	cat <<EOF
Usage: $(basename "$0") [CLIENT_NAME]

Issue a client certificate from the USB CA bundle and install:
  ca.crt, \${CLIENT_NAME}.crt, \${CLIENT_NAME}.key
to ${DEST_DIR} (only these three files; ca.key stays on the USB).

Environment:
  GREENSEER_CERTS_DIR    Target directory (default: /opt/greenseer/certs)
  GREENSEER_CLIENT_NAME  Default cert basename (default: agent)
EOF
}

die() {
	echo "error: $*" >&2
	exit 1
}

install_file() {
	local src="$1"
	local dest="$2"
	local mode="$3"

	if [[ -w ${DEST_DIR} ]]; then
		install -m "${mode}" "${src}" "${dest}"
	elif command -v sudo >/dev/null 2>&1; then
		sudo install -m "${mode}" "${src}" "${dest}"
	else
		die "cannot write to ${DEST_DIR}; run as root or set GREENSEER_CERTS_DIR"
	fi

	stat "${dest}"
}

case "${CLIENT_NAME}" in
-h | --help)
	usage
	exit 0
	;;
*) ;;
esac

command -v openssl >/dev/null 2>&1 || die "openssl not found"
[[ -x ${GENERATE} ]] || die "missing executable ${GENERATE}"
[[ -f ${CA_DIR}/ca.crt && -f ${CA_DIR}/ca.key ]] ||
	die "CA bundle not found in ${CA_DIR} (need ca.crt and ca.key)"

echo "CA bundle : ${CA_DIR}"
echo "Client name: ${CLIENT_NAME}"
echo "Target dir: ${DEST_DIR}"
echo

"${GENERATE}" client "${CLIENT_NAME}" "${CA_DIR}"

CLIENT_CRT="${CA_DIR}/${CLIENT_NAME}.crt"
CLIENT_KEY="${CA_DIR}/${CLIENT_NAME}.key"
[[ -f ${CLIENT_CRT} && -f ${CLIENT_KEY} ]] ||
	die "expected ${CLIENT_CRT} and ${CLIENT_KEY} after issuance"

if ! openssl verify -CAfile "${CA_DIR}/ca.crt" "${CLIENT_CRT}" >/dev/null; then
	die "certificate verification failed for ${CLIENT_CRT}"
fi

if [[ ! -d ${DEST_DIR} ]]; then
	if [[ -w "$(dirname "${DEST_DIR}")" ]]; then
		mkdir -p "${DEST_DIR}"
	elif command -v sudo >/dev/null 2>&1; then
		sudo mkdir -p "${DEST_DIR}"
	else
		die "cannot create ${DEST_DIR}; run as root or set GREENSEER_CERTS_DIR"
	fi
fi

echo ===============
install_file "${CA_DIR}/ca.crt" "${DEST_DIR}/ca.crt" 644
echo ===============
install_file "${CLIENT_CRT}" "${DEST_DIR}/${CLIENT_NAME}.crt" 644
echo ===============
install_file "${CLIENT_KEY}" "${DEST_DIR}/${CLIENT_NAME}.key" 600
echo ===============

echo
echo "Installed to ${DEST_DIR}:"
echo "  ca.crt"
echo "  ${CLIENT_NAME}.crt"
echo "  ${CLIENT_NAME}.key"
echo
