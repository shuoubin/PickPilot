#pragma once

#include "site_dao.hpp"

namespace greenseer {

// user_info 集合的读写；site_dao 用于 site_name 冗余字段的查询
class UserDao {
 public:
  UserDao(mongocxx::pool &pool, SiteDao &site_dao);

  bool Count(int64_t &count);
  bool Create(const CreateUserHttpRequest &request,
              const std::string &password_hash,
              CreateUserHttpResponse &response);
  bool GetByUsername(const std::string &username, UserInfo &user,
                     std::string &password_hash);
  bool GetById(const std::string &user_id, UserInfo &user);
  bool List(ListUsersHttpResponse &response);
  bool Update(const UpdateUserHttpRequest &request,
              const std::optional<std::string> &password_hash);
  bool Delete(const std::string &user_id);

 private:
  mongocxx::pool &pool_;
  SiteDao &site_dao_;
};
}  // namespace greenseer
