# agent-mongodb-sync

MongoDB Change Streams sync agent for greenseer. Each site runs one instance that watches the local `necessi` database and replicates changes to the cloud MongoDB.

## Synced collections

| Collection           | Strategy                                            |
| -------------------- | --------------------------------------------------- |
| `calibration_data`   | Replace by `_id` (source `_id` preserved on target) |
| `grab_data_detail`   | Replace by `_id` (source `_id` preserved on target) |
| `picture_summary`    | Replace by `_id` (source `_id` preserved on target) |
| `params_manager`     | Replace by `_id` (source `_id` preserved on target) |
| `workstation_info`   | Replace by `_id` (source `_id` preserved on target) |
| `failed_daily_stats` | Replace by `_id` (source `_id` preserved on target) |

On startup the agent verifies the default `_id` index exists on each target
collection (MongoDB creates it automatically; the check is idempotent).
Upserts use `{ _id: <source _id> }` so lookups use the built-in `_id` index.

**Note:** Older sync runs wrote documents keyed by `_oid`. After upgrading,
re-run backfill (clear the collection resume token / `backfillCompleted` flag in
`resume-tokens.json` if needed) or remove stale `_oid`-keyed rows on the target
to avoid duplicates.

When `SYNC_MIN_TIMESTAMP` is set (format `YYYY-MM-DD_HH:MM:SS.mmm`), only documents with a timestamp **greater than or equal to** that value are synced for:

| Collection         | Timestamp field     |
| ------------------ | ------------------- |
| `grab_data_detail` | `current_stamp_str` |
| `picture_summary`  | `timestamp`         |

Documents missing the timestamp field are skipped. Other collections are unaffected. When unset, all documents sync as before.

## Prerequisites

1. Source MongoDB must be a **replica set** (required for change streams).
2. Outbound network access from the site to the cloud MongoDB URI.
3. Unique `SITE_ID` per deployment.

Check replica set readiness (after `npm run setup-local-mongo`):

```bash
# Devcontainer: gateway is usually 172.18.0.1 (see `ip route | awk '/default/ {print $3}'`)
SOURCE_MONGO_URI='mongodb://172.18.0.1:27018/?replicaSet=rs0&directConnection=true' npm run check-rs
```

Do **not** use port `27017` for sync testing — that is typically standalone MongoDB from `compose.mongodb.yml` (`not running with --replSet`).

check default route

```bash
ip route | awk '/default/ {print $3}'
```

## Configuration

See root [`.env.example`](../.env.example) for all variables. Required:

- `SITE_ID`
- `SOURCE_MONGO_URI`
- `TARGET_MONGO_URI`

Optional:

- `SYNC_MIN_TIMESTAMP` — minimum document timestamp for filtered collections (see table above)
- `DATA_CLEAN_ENABLED` — enable periodic data cleaning (default `true`)
- `DATA_CLEAN_COLLECTIONS` — collections to clean (default `grab_data_detail,picture_summary,packages_info_items`)
- `DATA_CLEAN_RETENTION_DAYS` — delete documents older than N days (default `30`)
- `DATA_CLEAN_BATCH_SIZE` — documents per delete batch (default `1000`)
- `DATA_CLEAN_SCHEDULE_HOUR` — hour of day to run (default `3`, i.e. 03:00)
- `DATA_CLEAN_SCHEDULE_MINUTE` — minute of hour to run (default `0`)

## Data cleaning

The agent includes a periodic data cleaner that removes old documents from
the **source** (local) database to keep its size under control. This runs
independently of the sync process.

| Collection            | Timestamp field     | Retention |
| --------------------- | ------------------- | --------- |
| `grab_data_detail`    | `current_stamp_str` | 30 days   |
| `picture_summary`     | `timestamp`         | 30 days   |
| `packages_info_items` | `timestamp`         | 30 days   |

The cleaner runs once daily (default 03:00). Each run:

1. Computes a cutoff timestamp (`now − retentionDays`).
2. Scans each configured collection for documents whose timestamp field is
   **strictly less than** the cutoff (`$lt`).
3. Deletes matching documents in configurable batch sizes (default 1000).

Documents missing the timestamp field are **not** deleted.

Set `DATA_CLEAN_ENABLED=false` to disable cleaning entirely.

## Local development

```bash
cd agent-mongodb-sync
npm ci
npm run build
SITE_ID=dev \
SOURCE_MONGO_URI='mongodb://172.18.0.1:27018/?replicaSet=rs0&directConnection=true' \
TARGET_MONGO_URI='mongodb://172.18.0.1:27019/?replicaSet=rs0&directConnection=true' \
RESUME_TOKEN_PATH=/workspace/agent-mongodb-sync/.local/resume-tokens.json \
npm start
```

## Docker Compose

### Local MongoDB (source + target)

Two standalone replica sets for testing sync on the host (`mongo-a` → 27018, `mongo-b` → 27019):

```bash
cd agent-mongodb-sync
npm run setup-local-mongo
# or manually:
# docker compose up -d
```

`docker compose up` auto-runs one-shot init containers (`mongo-a-init`, `mongo-b-init`) that call `rs.initiate()` when needed. Manual init is only required after `docker compose down -v` if auto-init failed:

```bash
docker exec -it mongo-a mongosh --eval 'rs.initiate({_id:"rs0", members:[{_id:0, host:"mongo-a:27017"}]})'
docker exec -it mongo-b mongosh --eval 'rs.initiate({_id:"rs0", members:[{_id:0, host:"mongo-b:27017"}]})'
```

Use in-container hostnames (`mongo-a:27017`, `mongo-b:27017`) for replica set members. From the **host**, always add `directConnection=true` so the driver does not try to reach `mongo-b:27017` directly:

```bash
mongosh "mongodb://127.0.0.1:27019/?replicaSet=rs0&directConnection=true" --eval 'rs.status().ok'
```

If `rs.status()` reports `InvalidReplicaSetConfig`, the volume has a stale member address (e.g. `172.17.x.x`). Reset and re-init:

```bash
docker compose down -v
docker compose up -d
# 等容器起来后
docker exec -it mongo-a mongosh --eval 'rs.initiate({_id:"rs0", members:[{_id:0, host:"mongo-a:27017"}]})'
docker exec -it mongo-b mongosh --eval 'rs.initiate({_id:"rs0", members:[{_id:0, host:"mongo-b:27017"}]})'
```

Use in-container hostnames for replica set members. From the host, add `directConnection=true` in the URI (see README). Each instance is its own single-node `rs0`.

### Sync agent (per site)

Deploy per site:

```bash
docker compose -f compose.sync.yml up -d --build
```

Health endpoints:

- `GET /health` — JSON status per collection
- `GET /metrics` — Prometheus text format

## Resume tokens

Resume tokens are stored at `/var/lib/agent-mongodb-sync/resume-tokens.json` (persisted via Docker volume `sync-state`). If the oplog window is exceeded, the agent clears the token and runs a full backfill automatically.

## Delete handling

Source-side document deletions (whether manual or performed by the built-in
DataCleaner) are **never** synced to the cloud. This is hardcoded to protect
cloud data integrity — the cloud retains a complete historical record even as
the local database prunes old documents.

The `syncDeletes` flag is fixed to `false` and cannot be changed via
environment variables.
