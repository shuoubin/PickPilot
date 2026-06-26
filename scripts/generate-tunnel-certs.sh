#!/usr/bin/env bash
# Generate dev mTLS certificates for Greenseer tunnel.
#
# Usage:
#   ./scripts/generate-tunnel-certs.sh [OUT_DIR]
#
# Optional environment variables (server SAN):
#   TUNNEL_SERVER_DNS   DNS name (default: robot-manager)
#   TUNNEL_SERVER_IP    IP address (default: 10.0.0.12; set empty to omit)
set -euo pipefail

OUT_DIR="${1:-./certs}"
SERVER_DNS="${TUNNEL_SERVER_DNS:-robot-manager}"
SERVER_IP="${TUNNEL_SERVER_IP:-10.0.0.12}"

mkdir -p "${OUT_DIR}"
cd "${OUT_DIR}"

echo "OUT_DIR = ${OUT_DIR}"
echo "SERVER_DNS = ${SERVER_DNS}"
echo "SERVER_IP = ${SERVER_IP:-<none>}"

openssl genrsa -out ca.key 4096
openssl req -x509 -new -nodes -key ca.key -sha256 -days 3650 \
	-subj "/CN=Greenseer CA" -out ca.crt

cat >server.cnf <<EOF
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
	echo "IP.1 = ${SERVER_IP}" >>server.cnf
fi

openssl genrsa -out server.key 2048
openssl req -new -key server.key -config server.cnf -out server.csr
openssl x509 -req -in server.csr -CA ca.crt -CAkey ca.key -CAcreateserial \
	-out server.crt -days 825 -sha256 -extfile server.cnf -extensions v3_req

openssl genrsa -out agent.key 2048
openssl req -new -key agent.key -subj "/CN=agent-node" -out agent.csr
openssl x509 -req -in agent.csr -CA ca.crt -CAkey ca.key -CAcreateserial \
	-out agent.crt -days 825 -sha256

rm -f server.csr agent.csr server.cnf
echo "Certificates written to ${OUT_DIR}"
echo "Server SAN: DNS:${SERVER_DNS}${SERVER_IP:+, IP:${SERVER_IP}}"
