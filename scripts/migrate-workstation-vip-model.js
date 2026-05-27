/**
 * 将工位/容器数据迁移到 VIP 模型（server_id -> vip/vport，container 内嵌工位文档）。
 *
 * 用法:
 *   mongosh "mongodb://127.0.0.1:27017" --file scripts/migrate-workstation-vip-model.js
 *
 * 环境变量（可选）:
 *   DEFAULT_AGENT_VPORT  默认 Agent gRPC 端口，默认 50051
 */

const DEFAULT_AGENT_VPORT = parseInt(
  process.env.DEFAULT_AGENT_VPORT || "50051",
  10,
);

const dbGreenseer = db.getSiblingDB("greenseer");
const dbNecessi = db.getSiblingDB("necessi");
const workstations = dbNecessi.workstation_info;
const servers = dbGreenseer.server_info;
const legacyContainers = dbGreenseer.container_info;

function serverIpById(serverId) {
  if (!serverId) return null;
  let oid;
  try {
    oid = ObjectId(serverId);
  } catch (e) {
    return null;
  }
  const doc = servers.findOne({ _id: oid });
  return doc ? doc.ip : null;
}

let migratedVip = 0;
let skippedVip = 0;
let embeddedContainers = 0;

workstations.find({}).forEach((ws) => {
  const id = ws._id;
  const setFields = {};
  const unsetFields = {};

  if (!ws.vip || !ws.vport) {
    const serverId = ws.server_id;
    const vip = serverIpById(serverId);
    if (vip) {
      setFields.vip = vip;
      setFields.vport = DEFAULT_AGENT_VPORT;
      migratedVip++;
    } else {
      print(
        `WARN: 工位 ${id} 缺少 vip/vport 且无法从 server_id=${serverId} 推导，请手工处理`,
      );
      skippedVip++;
    }
    if (serverId) {
      unsetFields.server_id = "";
    }
  }

  if (!ws.container) {
    const legacy = legacyContainers.findOne({ workstation_id: id.str });
    if (legacy) {
      setFields.container = {
        name: legacy.name,
        image: legacy.image,
        status: 1, // CONTAINER_STATE_CREATED
      };
      embeddedContainers++;
    }
  }

  const update = {};
  if (Object.keys(setFields).length > 0) {
    update.$set = setFields;
  }
  if (Object.keys(unsetFields).length > 0) {
    update.$unset = unsetFields;
  }
  if (Object.keys(update).length > 0) {
    workstations.updateOne({ _id: id }, update);
  }
});

print("迁移完成:");
print(`  vip/vport 自动填充: ${migratedVip}`);
print(`  需手工处理工位: ${skippedVip}`);
print(`  内嵌 container 字段: ${embeddedContainers}`);
print(
  "请确认 vport 与线上 Agent 监听端口一致；无法推导 vip 的工位需手工写入 vip/vport。",
);
