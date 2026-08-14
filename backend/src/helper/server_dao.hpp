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

 private:
  mongocxx::pool &pool_;
};
}  // namespace greenseer
