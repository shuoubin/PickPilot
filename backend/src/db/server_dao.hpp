#pragma once

#include "site_dao.hpp"

namespace greenseer {

// server_info 集合的读写；site_dao 用于读取时 join 填充 site_name
class ServerDao {
 public:
  ServerDao(mongocxx::pool &pool, SiteDao &site_dao);

  bool List(ListServersHttpResponse &response,
            std::optional<std::string_view> site_id = std::nullopt);
  bool Create(const CreateServerHttpRequest &request,
              CreateServerHttpResponse &response);
  bool Delete(const DeleteServerHttpRequest &request,
              DeleteServerHttpResponse &response);
  bool GetById(const std::string &server_id, ServerInfo &info);

  bool UpdateServerVipConfig(
      const std::string &server_id,
      const google::protobuf::RepeatedPtrField<VipConfig> &vip_configs);
  bool FindMasterServerForVipInSite(std::string_view site_id,
                                    const std::string &virtual_ip,
                                    const std::string &exclude_server_id,
                                    ServerInfo &out);

 private:
  mongocxx::pool &pool_;
  SiteDao &site_dao_;
};
}  // namespace greenseer
