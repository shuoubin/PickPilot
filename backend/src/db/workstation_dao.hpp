#pragma once

#include <string>
#include <vector>

#include "site_dao.hpp"
#include "workstation_http.pb.h"

namespace greenseer {

// workstation_info 集合的只读查询（云端库，agent 写站点本地库 +
// agent-mongodb-sync 同步上云；本地软删除 tombstone deleted=true
// 同步后由本 DAO 过滤）；site_dao 用于读取时 join 填充 site_name
class WorkstationDao {
 public:
  // 工位路由信息（删除/更新下发 MQTT 命令需要 site_id 定位并做权限校验）
  struct WorkstationInfoDoc {
    std::string name;
    std::string site_id;
    std::string vip;
  };

  WorkstationDao(mongocxx::pool &pool, SiteDao &site_dao);

  bool List(ListWorkstationsHttpResponse &response,
            std::optional<std::string_view> site_id = std::nullopt);
  // 按 workstation_id 查路由信息；不存在返回 false
  bool Get(const std::string &workstation_id, WorkstationInfoDoc &info);
  // 批量查多个 vip 下的工位名（本场地、未软删；告警托管过滤用）。
  // vips 为空直接返回 true 且 names 为空
  bool ListWorkstationNamesByVips(const std::vector<std::string> &vips,
                                  const std::string &site_id,
                                  std::vector<std::string> &names);

 private:
  mongocxx::pool &pool_;
  SiteDao &site_dao_;
};
}  // namespace greenseer
