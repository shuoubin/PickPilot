#pragma once

#include <map>
#include <string>

namespace greenseer {

// site_info 集合的读写。
// site_name 是 site_info 的权威字段：其余集合只存 site_id，
// 读取时经 GetName/GetSiteNameMap join 填充（旧快照字段已停止写入，
// 仅在 site 表查不到时兜底展示）。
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
  // 全量 site_id -> site_name 映射：场地表很小，List 类接口补名用
  std::map<std::string, std::string> GetSiteNameMap();

 private:
  mongocxx::pool &pool_;
};

// 用 site_id->site_name 映射填充列表项的 site_name（join 查询）。
// site 表查不到（孤儿 site_id）时保留文档里的旧快照兜底。
template <typename RepeatedMessage>
inline void FillSiteNamesFromMap(
    RepeatedMessage *items,
    const std::map<std::string, std::string> &site_names) {
  for (auto &item : *items) {
    const auto it = site_names.find(item.site_id());
    if (it != site_names.end()) {
      item.set_site_name(it->second);
    }
  }
}

}  // namespace greenseer
