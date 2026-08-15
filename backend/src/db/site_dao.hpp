#pragma once

namespace greenseer {

// site_info 集合的读写
class SiteDao {
 public:
  explicit SiteDao(mongocxx::pool &pool);

  bool List(ListSiteHttpResponse &response,
            std::optional<std::string_view> site_id = std::nullopt);
  bool Create(const CreateSiteHttpRequest &request,
              CreateSiteHttpResponse &response);
  bool Update(const UpdateSiteHttpRequest &request,
              UpdateSiteHttpResponse &response);
  bool Delete(const DeleteSiteHttpRequest &request,
              DeleteSiteHttpResponse &response);
  bool GetName(const std::string &site_id, std::string &site_name);

 private:
  mongocxx::pool &pool_;
};
}  // namespace greenseer
