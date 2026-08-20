#pragma once

#include <mongocxx/pool.hpp>

#include "workstation_http.pb.h"

namespace greenseer {

// 版本更新记录（necessi.update_version）：deploy 成功后由后端写入云端库，
// 供 /api/necessi/update-versions 查询（写入语义与旧版 InsertUpdateVersion
// 一致：仅更新已生效而写记录失败时由调用方降级告警）
class UpdateVersionDao {
 public:
  explicit UpdateVersionDao(mongocxx::pool &pool);

  bool Insert(const std::string &workstation_id, const std::string &version,
              const std::string &container_name, const std::string &image,
              const std::string &previous_version);
  bool List(const QueryUpdateVersionRequest &request,
            QueryUpdateVersionResponse &response);

 private:
  mongocxx::pool &pool_;
};

}  // namespace greenseer
