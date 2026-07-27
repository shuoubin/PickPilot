# MongoDB 副本集 — 生产部署操作手册

---

## 数据目录结构

每台 MongoDB 机器的所有数据统一在 `/data/mongodb/` 下：

```text
/data/mongodb/
├── keyfile          # 集群内部认证密钥（所有节点内容相同）
├── data/            # MongoDB 数据文件（--dbpath）
└── config/          # MongoDB 副本集配置（--configdb）
```

部署脚本位于项目仓库的 `mongodb-cluster/`：

```text
mongodb-cluster/
├── compose.yaml              # 单节点容器定义（资源/WiredTiger/挂载）
├── deploy-mongo.sh           # 统一部署脚本（init / join / status）
└── README.md
```

---

## 场景：3 台机器组成副本集

假设三台机器 IP 分别为 `10.0.0.10`、`10.0.0.11`、`10.0.0.12`。

### 机器 A（10.0.0.10）— 部署首节点

#### 1. 部署首节点

```bash
export THIS_HOST_IP='10.0.0.10'
export MONGO_APP_PASSWORD='YourStr0ngP@ss!'
sudo -E bash deploy-mongo.sh init
```

> `sudo -E` 保留环境变量，确保 `MONGO_APP_PASSWORD` 传入脚本。

脚本自动：

1. 创建 `/data/mongodb/{keyfile,data,config}` 目录
2. `docker compose up -d --wait`（等待 healthcheck 通过）
3. `rs.initiate()` 初始化单节点副本集
4. 创建 `necessi` 库 + `necessi` 用户（readWrite）
5. 输出连接信息

#### 2. 验证

```bash
docker exec mongodb mongosh --quiet --eval "rs.status()"

mongosh "mongodb://necessi:<password>@10.0.0.10:27017/necessi?replicaSet=rs0&authSource=necessi"
```

---

### 机器 B（10.0.0.11）— 加入集群

#### 1. 加入集群

```bash
export THIS_HOST_IP='10.0.0.11'
export PRIMARY_HOST='10.0.0.10'
sudo -E bash deploy-mongo.sh join
```

脚本自动：

1. 验证到 PRIMARY 网络可达
2. 创建数据目录 + `docker compose up -d --wait`
3. `rs.add('10.0.0.11:27017')` 加入副本集
4. 等待初始同步完成 → `SECONDARY`

---

### 最终验证

```bash
# 方式一：status 命令（推荐，可查到 PRIMARY）
sudo bash deploy-mongo.sh status

# 方式二：直接查 mongosh
docker exec mongodb mongosh --quiet --eval "rs.status()"
# 应显示 3 个成员：1 PRIMARY + 2 SECONDARY
```

应用连接字符串（高可用）：

```text
mongodb://necessi:<password>@10.0.0.10:27017,10.0.0.11:27017,10.0.0.12:27017/necessi?replicaSet=rs0&authSource=necessi
```

---

## `deploy-mongo.sh` 的环境变量

| 变量                  | 默认值           | 说明                                    |
| --------------------- | ---------------- | --------------------------------------- |
| `THIS_HOST_IP`        | **必填**         | 本机 IP（其他节点用来连接此节点的地址） |
| `MONGO_APP_PASSWORD`  | **必填**（init） | 应用密码（≥8 位）                       |
| `PRIMARY_HOST`        | **必填**（join） | PRIMARY 的 IP                           |
| `MONGO_CPU_LIMIT`     | `6`              | CPU 核数上限                            |
| `MONGO_MEMORY_LIMIT`  | `8g`             | 内存上限                                |
| `WIREDTIGER_CACHE_GB` | `4`              | WiredTiger 缓存 (GB)                    |
| `REPLICA_SET_NAME`    | `rs0`            | 副本集名                                |

> 镜像 (`mongo:7.0.2`)、端口 (`27017`)、数据路径 (`/data/mongodb/`) 已硬编码在 `compose.yaml` 中。

---
