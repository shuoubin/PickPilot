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
  // 查询场地是否生产环境；缺省（字段缺失）按 true 处理。
  // 返回 false 表示查不到该场地文档（调用方按需回退默认值）。
  bool GetProduction(const std::string &site_id, bool &is_production);

 private:
  mongocxx::pool &pool_;
};
}  // namespace greenseer
