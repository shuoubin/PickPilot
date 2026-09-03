#pragma once

#include <mongocxx/pool.hpp>

#include "server_http.pb.h"

namespace greenseer {

// agent 版本更新记录（necessi.agent_update_version）：update 命令成功回复后
// 由后端写入云端库，供 /api/server/agent/update-versions 查询。
// result 语义：acknowledged（MQTT 成功回复）| confirmed | failed（预留）。
class AgentUpdateDao {
 public:
  explicit AgentUpdateDao(mongocxx::pool &pool);

  bool Insert(const std::string &server_id, const std::string &version,
              const std::string &previous_version,
              const std::string &config_overrides);
  bool List(const QueryAgentUpdateVersionRequest &request,
            QueryAgentUpdateVersionResponse &response);

 private:
  mongocxx::pool &pool_;
};

}  // namespace greenseer
