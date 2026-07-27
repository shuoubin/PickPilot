#!/usr/bin/env bash

set -euo pipefail
cd "$(dirname "$0")"

MODE="${1-}"

# ── Constants (image, port, paths — in sync with compose.yaml) ─
readonly MONGO_IMAGE=mongo:7.0.2
readonly MONGO_PORT=27017
readonly MONGO_DATA_DIR=/data/mongodb/data
readonly MONGO_CONFIG_DIR=/data/mongodb/config
readonly KEYFILE_PATH=/data/mongodb/keyfile
readonly REPLICA_SET_NAME="${REPLICA_SET_NAME:-rs0}"
readonly MONGO_APP_DATABASE=necessi
readonly MONGO_APP_USERNAME=necessi
readonly COMPOSE_FILE="${COMPOSE_FILE:-./compose.yaml}"

# ── Hardware defaults ─────────────────────────────────────────
export MONGO_CPU_LIMIT="${MONGO_CPU_LIMIT:-6}"
export MONGO_MEMORY_LIMIT="${MONGO_MEMORY_LIMIT:-8g}"
export WIREDTIGER_CACHE_GB="${WIREDTIGER_CACHE_GB:-4}"

# ── Usage ─────────────────────────────────────────────────────
usage() {
	echo "1. 创建集群首个节点的场景:"
	echo "	export THIS_HOST_IP='10.0.0.11'"
	echo "	export MONGO_APP_PASSWORD='YourStr0ngP@ss!'"
	echo "  sudo -E bash deploy-mongo.sh init"
	echo "2. 其余节点加入已有集群的场景:"
	echo "	export THIS_HOST_IP='10.0.0.12'"
	echo "	export PRIMARY_HOST='10.0.0.11'"
	echo "  sudo -E bash deploy-mongo.sh join"
	echo "3. 查看集群状态的场景:"
	echo "  sudo -E bash deploy-mongo.sh status"
	echo "4. 其余可选环境变量:"
	echo "	MONGO_CPU_LIMIT     default 6"
	echo "	MONGO_MEMORY_LIMIT  default 8g"
	echo "	WIREDTIGER_CACHE_GB default 4"
	exit 1
}

# ── Ensure keyfile exists ─────────────────────────────────────
ensure_keyfile() {
	local mode="${1-}"

	if [[ -f ${KEYFILE_PATH} ]]; then
		chmod 400 "${KEYFILE_PATH}"
		chown 999:999 "${KEYFILE_PATH}" 2>/dev/null || true
		echo "  keyfile : ${KEYFILE_PATH} (permissions fixed)"
		return 0
	fi

	if [[ ${mode} == "init" ]]; then
		echo "  Generating keyfile at ${KEYFILE_PATH} …"
		mkdir -p "$(dirname "${KEYFILE_PATH}")"
		openssl rand -base64 756 >"${KEYFILE_PATH}"
		chmod 400 "${KEYFILE_PATH}"
		chown 999:999 "${KEYFILE_PATH}" 2>/dev/null || true
		echo "  [OK]  keyfile generated (permissions 400)."
		return 0
	fi

	echo "[ERROR] keyfile not found at ${KEYFILE_PATH}"
	echo "        Copy it from the first node before joining:"
	echo "        sudo scp user@<first-node>:${KEYFILE_PATH} ${KEYFILE_PATH}"
	exit 1
}

# ── Create data directories ───────────────────────────────────
prepare_dirs() {
	echo "=== Step 1: Prepare directories ==="
	mkdir -p "${MONGO_DATA_DIR}" "${MONGO_CONFIG_DIR}"
	chown -R 999:999 "${MONGO_DATA_DIR}" "${MONGO_CONFIG_DIR}" 2>/dev/null || true
	echo "  Data dir : ${MONGO_DATA_DIR}"
	echo "  Conf dir : ${MONGO_CONFIG_DIR}"
}

# ── Start container ───────────────────────────────────────────
start_container() {
	echo "=== Step 2: Start container via Compose ==="
	docker compose -f "${COMPOSE_FILE}" down --remove-orphans 2>/dev/null || true
	docker compose -f "${COMPOSE_FILE}" up -d --wait
	echo "  Container<mongodb:${MONGO_PORT}> start"
}

# ═══════════════════════════════════════════════════════════════
#  INIT  —  deploy the FIRST node
# ═══════════════════════════════════════════════════════════════
do_init() {
	MONGO_APP_PASSWORD="${MONGO_APP_PASSWORD-}"
	THIS_HOST_IP="${THIS_HOST_IP-}"

	if [[ -z ${MONGO_APP_PASSWORD} ]] || [[ ${#MONGO_APP_PASSWORD} -lt 8 ]]; then
		echo "[ERROR] MONGO_APP_PASSWORD must be set (≥ 8 characters)."
		exit 1
	fi

	if [[ -z ${THIS_HOST_IP} ]]; then
		echo "[ERROR] THIS_HOST_IP must be set (this machine's IP that other nodes will use)."
		echo "        export THIS_HOST_IP='10.0.0.10'"
		exit 1
	fi

	echo "=== Step 0: Check keyfile ==="
	ensure_keyfile init
	prepare_dirs
	start_container

	# ── Initiate replica set ────────────────────────────────────
	echo "=== Step 3: Initiate replica set ==="
	docker exec mongodb mongosh -u admin -p admin123 --authenticationDatabase admin --quiet --eval "
    try {
      rs.initiate({
        _id: '${REPLICA_SET_NAME}',
        members: [{ _id: 0, host: '${THIS_HOST_IP}:${MONGO_PORT}', priority: 2 }]
      });
    } catch (err) {
      if (err.message && err.message.includes('already initialized')) {
        print('[SKIP] Replica set already initialized.');
      } else { throw err; }
    }
  "

	echo "  Waiting for PRIMARY election …"
	for i in $(seq 1 15); do
		local state
		state=$(docker exec mongodb mongosh -u admin -p admin123 --authenticationDatabase admin --quiet --eval "
      rs.status().members.find(m => m.self === true).stateStr
    " 2>/dev/null || echo "UNKNOWN")
		if [[ ${state} == "PRIMARY" ]]; then
			echo "  Node is PRIMARY."
			break
		fi
		echo "  State: ${state} (${i}/15)"
		sleep 2
	done

	# ── Create application user ─────────────────────────────────
	echo "=== Step 4: Create application user ==="
	docker exec mongodb mongosh -u admin -p admin123 --authenticationDatabase admin --quiet --eval "
    const targetDb = db.getSiblingDB('${MONGO_APP_DATABASE}');
    if (targetDb.getUser('${MONGO_APP_USERNAME}')) {
      print('[SKIP] User \"${MONGO_APP_USERNAME}\" already exists.');
    } else {
      targetDb.createUser({
        user: '${MONGO_APP_USERNAME}',
        pwd:  '${MONGO_APP_PASSWORD}',
        roles: [{ role: 'readWrite', db: '${MONGO_APP_DATABASE}' }],
      });
      print('[OK] User \"${MONGO_APP_USERNAME}\" created.');
    }
  "

	echo ""
	echo "======================================"
	echo "  First node deployed successfully"
	echo "======================================"
	echo ""
	echo "  Replica set : ${REPLICA_SET_NAME}"
	echo "  Address     : ${THIS_HOST_IP}:${MONGO_PORT}"
	echo "  Database    : ${MONGO_APP_DATABASE}"
	echo "  User        : ${MONGO_APP_USERNAME}"
	echo ""
	echo "  Connection string:"
	echo "  mongodb://${MONGO_APP_USERNAME}:<password>@${THIS_HOST_IP}:${MONGO_PORT}/${MONGO_APP_DATABASE}?replicaSet=${REPLICA_SET_NAME}&authSource=${MONGO_APP_DATABASE}"
}

# ═══════════════════════════════════════════════════════════════
#  JOIN  —  add a node to an existing cluster
# ═══════════════════════════════════════════════════════════════
do_join() {
	PRIMARY_HOST="${PRIMARY_HOST-}"
	THIS_HOST_IP="${THIS_HOST_IP-}"
	local primary_port=27017

	if [[ -z ${PRIMARY_HOST} ]]; then
		echo "[ERROR] PRIMARY_HOST is required for join mode."
		echo "        export PRIMARY_HOST='10.0.0.10'"
		exit 1
	fi

	if [[ -z ${THIS_HOST_IP} ]]; then
		echo "[ERROR] THIS_HOST_IP must be set (this machine's IP that other nodes will use)."
		echo "        export THIS_HOST_IP='10.0.0.11'"
		exit 1
	fi

	# ── Step 1: Verify PRIMARY reachable FIRST ──────────────────
	echo "=== Step 1: Verify PRIMARY is reachable ==="
	if ! docker run --rm --network host "${MONGO_IMAGE}" \
		mongosh -u admin -p admin123 --authenticationDatabase admin --quiet --host "${PRIMARY_HOST}" --port "${primary_port}" \
		--eval "db.adminCommand('ping').ok" 2>/dev/null | grep -q '^1$'; then
		echo "[ERROR] Cannot reach PRIMARY at ${PRIMARY_HOST}:${primary_port}"
		exit 1
	fi
	echo "  PRIMARY ${PRIMARY_HOST}:${primary_port} is reachable."

	# ── Step 2: Ensure keyfile
	ensure_keyfile join

	prepare_dirs
	start_container

	# ── Add to replica set ──────────────────────────────────────
	echo "=== Step 3: Add node to replica set ==="
	local new_member="${THIS_HOST_IP}:${MONGO_PORT}"

	docker run --rm --network host "${MONGO_IMAGE}" \
		mongosh -u admin -p admin123 --authenticationDatabase admin --quiet --host "${PRIMARY_HOST}" --port "${primary_port}" \
		--eval "
      try {
        rs.add({ host: '${new_member}', priority: 1, votes: 1 });
        print('[OK] Added ${new_member} to replica set.');
      } catch (err) {
        if (err.message && err.message.includes('already')) {
          print('[SKIP] ${new_member} may already be a member.');
        } else { throw err; }
      }
    "

	# ── Confirm node was added ──────────────────────────────────
	echo "=== Step 4: Confirm node in replica set ==="
	local state
	for i in $(seq 1 10); do
		state=$(docker exec mongodb mongosh -u admin -p admin123 --authenticationDatabase admin --quiet --eval "
      rs.status().members.find(m => m.self === true).stateStr
    " 2>/dev/null || echo "STARTUP")
		echo "  State: ${state} (${i}/10)"
		if [[ ${state} != "STARTUP" ]]; then
			break
		fi
		sleep 1
	done

	echo ""
	echo "======================================"
	echo "  Node added to replica set"
	echo "======================================"
	echo ""
	echo "  Replica set : ${REPLICA_SET_NAME}"
	echo "  This address: ${THIS_HOST_IP}:${MONGO_PORT}"
	echo "  State       : ${state}"
	echo "  PRIMARY     : ${PRIMARY_HOST}:${primary_port}"
	echo ""
	if [[ ${state} == "SECONDARY" ]] || [[ ${state} == "PRIMARY" ]]; then
		echo "  Node is ready."
	else
		echo "  Initial sync in progress — this may take a while for large datasets."
		echo "  Monitor with:  sudo -E bash deploy-mongo.sh status"
	fi
}

# ═══════════════════════════════════════════════════════════════
#  STATUS  —  show replica-set state & find PRIMARY
# ═══════════════════════════════════════════════════════════════
do_status() {
	PRIMARY_HOST="${PRIMARY_HOST-}"

	# Prefer explicit PRIMARY_HOST; fallback to local container
	local target="${PRIMARY_HOST:-127.0.0.1}"
	local port=27017

	echo "=== Replica Set Status ==="
	echo "  target : ${target}:${port}"
	echo ""

	# Use a throwaway container so this works on any machine with Docker
	local output rc
	output=$(docker run --rm --network host "${MONGO_IMAGE}" \
		mongosh -u admin -p admin123 --authenticationDatabase admin --quiet --host "${target}" --port "${port}" \
		--eval "
			const status = rs.status();
			print('set     : ' + status.set);
			print('members : ' + status.members.length);
			print('');
			status.members.forEach(m => {
				const tag = (m.stateStr === 'PRIMARY') ? ' ★ PRIMARY' : '';
				print('  ' + m.name + '  [' + m.stateStr + ']  health=' + m.health + tag);
			});
			print('');
			const secondaries = status.members.filter(m => m.stateStr === 'SECONDARY').length;
			print('(' + status.members.length + ' node' + (status.members.length > 1 ? 's' : '') + ', ' + secondaries + ' secondary)');
		" 2>&1) && rc=0 || rc=$?

	if [[ ${rc} -ne 0 ]]; then
		echo "[ERROR] Cannot connect to ${target}:${port}"
		echo "        ${output}"
		echo "        If the cluster is on another host, set PRIMARY_HOST."
		exit 1
	fi

	echo "${output}"
}

# ═══════════════════════════════════════════════════════════════
#  Entry point
# ═══════════════════════════════════════════════════════════════
case "${MODE}" in
init) do_init ;;
join) do_join ;;
status) do_status ;;
*) usage ;;
esac
