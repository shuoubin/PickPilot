/**
 * 将 container_info 集合中的容器信息内嵌到工位文档（workstation_info.container）。
 *
 * 用法:
 *   mongosh "mongodb://127.0.0.1:27017" --file scripts/migrate-workstation-container-embed.js
 */

const dbNecessi = db.getSiblingDB("necessi");
const dbGreenseer = db.getSiblingDB("greenseer");
const workstations = dbNecessi.workstation_info;
const legacyContainers = dbGreenseer.container_info;

let embeddedContainers = 0;

workstations.find({}).forEach((ws) => {
  if (ws.container) {
    return;
  }
  const id = ws._id;
  const legacy = legacyContainers.findOne({ workstation_id: id.str });
  if (!legacy) {
    return;
  }
  workstations.updateOne(
    { _id: id },
    {
      $set: {
        container: {
          name: legacy.name,
          image: legacy.image,
          status: 1, // CONTAINER_STATE_CREATED
        },
      },
    },
  );
  embeddedContainers++;
});

print("迁移完成:");
print(`  内嵌 container 字段: ${embeddedContainers}`);
