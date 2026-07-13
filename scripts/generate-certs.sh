#!/usr/bin/env bash
# Generate dev mTLS certificates for Greenseer tunnel.
#
# Usage:
#   ./scripts/generate-tunnel-certs.sh ca [OUT_DIR]
#   ./scripts/generate-tunnel-certs.sh server [OUT_DIR]
#   ./scripts/generate-tunnel-certs.sh client NAME [OUT_DIR]
#   ./scripts/generate-tunnel-certs.sh all [OUT_DIR]
#   ./scripts/generate-tunnel-certs.sh [OUT_DIR]
#
# Optional environment variables:
#   TUNNEL_SERVER_DNS   Server DNS SAN (default: robot-manager)
#   TUNNEL_SERVER_IP    Server IP SAN (default: 10.0.0.12; set empty to omit)
#   TUNNEL_SERVER_NAME  Server cert basename (default: server)
#   TUNNEL_CA_FORCE       Set to 1 to overwrite an existing CA (ca command only)
set -euo pipefail

usage() {
	cat <<EOF
Usage:
  $(basename "$0") ca [OUT_DIR]
  $(basename "$0") server [OUT_DIR]
  $(basename "$0") client NAME [OUT_DIR]
  $(basename "$0") all [OUT_DIR]
  $(basename "$0") [OUT_DIR] # same as all

  OUT_DIR default set to ./certs

Environment:
  TUNNEL_SERVER_DNS    DNS name for server cert (default: robot-manager)
  TUNNEL_SERVER_IP     IP for server cert (default: 10.0.0.12; empty to omit)
  TUNNEL_SERVER_NAME   Server cert basename (default: server)
  TUNNEL_CA_FORCE      Set to 1 to overwrite existing CA
EOF
}

SERVER_DNS="${TUNNEL_SERVER_DNS:-robot-manager}"
SERVER_IP="${TUNNEL_SERVER_IP:-10.0.0.12}"
SERVER_NAME="${TUNNEL_SERVER_NAME:-server}"
CA_FORCE="${TUNNEL_CA_FORCE:-0}"

require_ca() {
	if [[ ! -f ca.crt || ! -f ca.key ]]; then
		echo "error: CA not found in ${OUT_DIR}; run '$(basename "$0") ca ${OUT_DIR}' first" >&2
		exit 1
	fi
}

issue_ca() {
	if [[ -f ca.crt && -f ca.key && ${CA_FORCE} != 1 ]]; then
		echo "CA already exists in ${OUT_DIR}; set TUNNEL_CA_FORCE=1 to overwrite"
		return 0
	fi

	openssl genrsa -out ca.key 4096
	openssl req -x509 -new -nodes -key ca.key -sha256 -days 3650 \
		-subj "/CN=Greenseer CA" -out ca.crt
	chmod 600 ca.key
	echo "CA written to ${OUT_DIR}/ca.crt"
}

issue_server() {
	require_ca

	local cnf="${SERVER_NAME}.cnf"
	local csr="${SERVER_NAME}.csr"
	local key="${SERVER_NAME}.key"
	local crt="${SERVER_NAME}.crt"

	cat >"${cnf}" <<EOF
[req]
distinguished_name = req_distinguished_name
req_extensions = v3_req
prompt = no

[req_distinguished_name]
CN = ${SERVER_DNS}

[v3_req]
subjectAltName = @alt_names

[alt_names]
DNS.1 = ${SERVER_DNS}
EOF

	if [[ -n ${SERVER_IP} ]]; then
		echo "IP.1 = ${SERVER_IP}" >>"${cnf}"
	fi

	openssl genrsa -out "${key}" 2048
	openssl req -new -key "${key}" -config "${cnf}" -out "${csr}"
	openssl x509 -req -in "${csr}" -CA ca.crt -CAkey ca.key -CAcreateserial \
		-out "${crt}" -days 825 -sha256 -extfile "${cnf}" -extensions v3_req
	chmod 600 "${key}"

	rm -f "${csr}" "${cnf}"
	echo "Server cert written to ${OUT_DIR}/${crt}"
	echo "Server SAN: DNS:${SERVER_DNS}${SERVER_IP:+, IP:${SERVER_IP}}"
}

issue_client() {
	local name="$1"
	require_ca

	local csr="${name}.csr"
	local key="${name}.key"
	local crt="${name}.crt"

	openssl genrsa -out "${key}" 2048
	openssl req -new -key "${key}" -subj "/CN=${name}" -out "${csr}"
	openssl x509 -req -in "${csr}" -CA ca.crt -CAkey ca.key -CAcreateserial \
		-out "${crt}" -days 825 -sha256
	chmod 600 "${key}"

	rm -f "${csr}"
	echo "Client cert written to ${OUT_DIR}/${crt}"
}

issue_all() {
	if [[ ! -f ca.crt || ! -f ca.key ]]; then
		issue_ca
	else
		echo "Reusing existing CA in ${OUT_DIR}"
	fi
	issue_server
	issue_client agent
	echo "Certificates written to ${OUT_DIR}"
}

CMD=""
OUT_DIR="./certs"
CLIENT_NAME=""

case "${1-}" in
-h | --help)
	usage
	exit 0
	;;
ca | server | all)
	CMD="$1"
	OUT_DIR="${2:-./certs}"
	;;
client)
	CMD="$1"
	if [[ -z ${2-} ]]; then
		echo "error: client name required" >&2
		usage >&2
		exit 1
	fi
	CLIENT_NAME="$2"
	OUT_DIR="${3:-./certs}"
	;;
"")
	CMD=all
	OUT_DIR="./certs"
	;;
*)
	if [[ -d $1 || $1 == ./* || $1 == ../* || $1 == /* ]]; then
		CMD=all
		OUT_DIR="$1"
	else
		echo "error: unknown command '$1'" >&2
		usage >&2
		exit 1
	fi
	;;
esac

mkdir -p "${OUT_DIR}"
cd "${OUT_DIR}"

echo "OUT_DIR = ${OUT_DIR}"

case "${CMD}" in
ca)
	issue_ca
	;;
server)
	echo "SERVER_DNS = ${SERVER_DNS}"
	echo "SERVER_IP = ${SERVER_IP:-<none>}"
	echo "SERVER_NAME = ${SERVER_NAME}"
	issue_server
	;;
client)
	echo "CLIENT_NAME = ${CLIENT_NAME}"
	issue_client "${CLIENT_NAME}"
	;;
all)
	echo "SERVER_DNS = ${SERVER_DNS}"
	echo "SERVER_IP = ${SERVER_IP:-<none>}"
	issue_all
	;;
*)
	echo "INVALID OPTIONS!"
	exit 1
	;;
esac
