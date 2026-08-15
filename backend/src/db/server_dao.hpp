#pragma once

namespace greenseer {

// server_info 集合的读写
class ServerDao {
 public:
  explicit ServerDao(mongocxx::pool &pool);

  bool List(ListServersHttpResponse &response,
            std::optional<std::string_view> site_id = std::nullopt);
  bool Create(const CreateServerHttpRequest &request,
              const std::string &site_name, CreateServerHttpResponse &response);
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
};
}  // namespace greenseer
