#pragma once

#include "workstation_http.pb.h"

namespace greenseer {

// workstation_info 集合的只读查询（云端库，agent 写站点本地库 +
// agent-mongodb-sync 同步上云；本地软删除 tombstone deleted=true
// 同步后由本 DAO 过滤）
class WorkstationDao {
 public:
  // 工位路由信息（deploy 下发 MQTT 命令需要 site_id/vip 定位）
  struct WorkstationInfoDoc {
    std::string name;
    std::string site_id;
    std::string vip;
  };

  explicit WorkstationDao(mongocxx::pool &pool);

  bool List(ListWorkstationsHttpResponse &response,
            std::optional<std::string_view> site_id = std::nullopt);
  // 按 workstation_id 查路由信息；不存在返回 false
  bool Get(const std::string &workstation_id, WorkstationInfoDoc &info);

 private:
  mongocxx::pool &pool_;
};
}  // namespace greenseer
