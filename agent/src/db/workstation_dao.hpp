#pragma once

#include <mongocxx/pool.hpp>
#include <string>
#include <vector>

#include "workstation_mqtt.pb.h"

namespace greenseer {

// params_manager 参数的内部表示
struct WorkstationParameter {
  std::string node_name;
  std::string param_key;
  int32_t param_type = 0;
  std::string param_value;
  bool can_modify = true;
  std::string description;
};

// 工位相关站点本地数据库操作（db: necessi，collection: workstation_info /
// params_manager）。本地库写入后由 agent-mongodb-sync 同步上云，云端不直写。
class WorkstationDao {
 public:
  // Create 结果：重名与一般失败分开，便于上层返回明确的错误消息
  enum class CreateStatus {
    kOk,  // 创建成功，workstation_id 已填充
    kDuplicateName,  // 同场地已存在同名工位（软删除 tombstone 不占用名字）
    kError,  // 数据库错误
  };

  explicit WorkstationDao(mongocxx::pool &pool);

  // 生成 bsoncxx::oid 作为 _id 并插入 workstation_info。工位名称在场地内
  // 唯一（软删除 tombstone 不占用名字）：插入前查重（兼容旧 name 字段），
  // 并发竞态由构造时创建的 (site_id, workstation_name) 部分唯一索引兜底。
  CreateStatus Create(const CreateWorkstationMqttRequest &request,
                      std::string &workstation_id);
  // 按 _id(oid) 查询工位名与 envs（版本更新编排用）；不存在返回 false
  bool Get(const std::string &workstation_id, std::string &name,
           std::vector<std::string> &envs);
  // 按 _id(oid) 查询工位名（删除前容器冲突检查用）；不存在返回 false
  bool GetName(const std::string &workstation_id, std::string &name);
  // 软删除：$set deleted=true（agent-mongodb-sync 只同步新增/更新，硬删除
  // 不会上云，云端会残留幽灵工位）；不存在返回 false
  bool Delete(const std::string &workstation_id);
  // delete_many params_manager by workstation_id
  bool DeleteParameters(const std::string &workstation_id);
  // bulk_write update_one upsert，键 = (workstation_id, node_name, param_key)
  bool UpsertParameters(const std::string &workstation_id,
                        const std::vector<WorkstationParameter> &parameters);
  // 按 vip + site_id 查询未软删除工位名（VIP 接管启动容器用）；vip 未来
  // 可能跨场地重复，必须用 site_id 限定本场地，避免误接管他场工位容器。
  // DB 异常返回 false，无匹配返回 true 且 names 为空。同时兼容旧字段 name。
  bool ListWorkstationsByVip(const std::string &vip, const std::string &site_id,
                             std::vector<std::string> &names);
  // 按 vip + site_id 查询未软删除工位 id（工位命令主题订阅用）；vip 未来
  // 可能跨场地重复，必须用 site_id 限定本场地，避免误订他场工位主题。
  // DB 异常返回 false，无匹配返回 true 且 ids 为空。
  bool ListWorkstationIdsByVip(const std::string &vip,
                               const std::string &site_id,
                               std::vector<std::string> &ids);
  // 人工部署/更新成功后写入 last_version（agent-mongodb-sync 同步上云）
  bool UpdateLastVersion(const std::string &workstation_id,
                         const std::string &last_version);
  // 读取 last_version；工位存在但字段缺失时返回 true 且 last_version 为空
  bool GetLastVersion(const std::string &workstation_id,
                      std::string &last_version);

 private:
  mongocxx::pool &pool_;
};

}  // namespace greenseer
