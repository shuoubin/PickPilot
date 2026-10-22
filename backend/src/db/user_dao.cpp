#include "user_dao.hpp"

#include <absl/log/log.h>

#include <cstdint>
#include <exception>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "bsoncxx/builder/basic/document-fwd.hpp"
#include "bsoncxx/document/view-fwd.hpp"
#include "bsoncxx/oid-fwd.hpp"
#include "db/site_dao.hpp"
#include "mongocxx/pool-fwd.hpp"
#include "mongodb_constants.hpp"
#include "time/timestamp.hpp"
#include "user_http.pb.h"

using bsoncxx::builder::basic::kvp;
using bsoncxx::builder::basic::make_document;

namespace greenseer {

namespace {

constexpr std::string_view kKeyUsername = "username";
constexpr std::string_view kKeyPasswordHash = "password_hash";
constexpr std::string_view kKeyUserRole = "role";
constexpr std::string_view kKeyCreatedAt = "created_at";

UserRole ParseUserRole(std::string_view role) {
  if (role == "admin") {
    return USER_ROLE_ADMIN;
  }
  if (role == "site_user") {
    return USER_ROLE_SITE;
  }
  return USER_ROLE_UNSPECIFIED;
}

std::string UserRoleToString(UserRole role) {
  switch (role) {
    case USER_ROLE_ADMIN:
      return "admin";
    case USER_ROLE_SITE:
      return "site_user";
    default:
      return "";
  }
}

void ApplyUserDocument(const bsoncxx::document::view &doc, UserInfo &user) {
  user.set_id(doc[kKeyId].get_oid().value.to_string());
  user.set_username(doc[kKeyUsername].get_string().value);
  user.set_role(ParseUserRole(doc[kKeyUserRole].get_string().value));
  auto iter = doc.find(kKeySiteId);
  if (iter != doc.end()) {
    user.set_site_id(iter->get_string().value);
  }
  iter = doc.find(kKeySiteName);
  if (iter != doc.end()) {
    user.set_site_name(iter->get_string().value);
  }
  iter = doc.find(kKeyCreatedAt);
  if (iter != doc.end()) {
    user.set_created_at(iter->get_string().value);
  }
}

}  // namespace

UserDao::UserDao(mongocxx::pool &pool, SiteDao &site_dao)
    : pool_(pool), site_dao_(site_dao) {
  try {
    auto client = pool_.acquire();
    auto user_collection = (*client)[kDbNecessi][kClUserInfo];
    user_collection.create_index(make_document(kvp(kKeyUsername, 1)),
                                 mongocxx::options::index{}.unique(true));
  } catch (const std::exception &e) {
    LOG(ERROR) << "Create index failed: " << e.what();
  }
}

bool UserDao::Count(int64_t &count) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClUserInfo];
    count = collection.count_documents({});
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "CountUsers failed: " << e.what();
    return false;
  }
}

bool UserDao::Create(const CreateUserHttpRequest &request,
                     const std::string &password_hash,
                     CreateUserHttpResponse &response) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClUserInfo];

    bsoncxx::builder::basic::document to_insert{};
    to_insert.append(kvp(kKeyUsername, request.username()));
    to_insert.append(kvp(kKeyPasswordHash, password_hash));
    to_insert.append(kvp(kKeyUserRole, UserRoleToString(request.role())));
    if (!request.site_id().empty()) {
      to_insert.append(kvp(kKeySiteId, request.site_id()));
    }
    to_insert.append(kvp(kKeyCreatedAt, GetCurrentTimeString()));

    auto result = collection.insert_one(to_insert.view());
    if (!result || result->result().inserted_count() == 0) {
      response.set_message("创建用户失败");
      return false;
    }
    response.set_id(result->inserted_id().get_oid().value.to_string());
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "CreateUser failed: " << e.what();
    response.set_message("用户名已存在");
    return false;
  }
}

bool UserDao::GetByUsername(const std::string &username, UserInfo &user,
                            std::string &password_hash) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClUserInfo];
    const auto doc =
        collection.find_one(make_document(kvp(kKeyUsername, username)));
    if (!doc) {
      return false;
    }
    ApplyUserDocument(doc->view(), user);
    password_hash = doc->view()[kKeyPasswordHash].get_string().value;
    // site_name 从 site_info join 填充（旧快照仅在查不到时兜底）
    if (!user.site_id().empty()) {
      std::string site_name;
      if (site_dao_.GetName(user.site_id(), site_name)) {
        user.set_site_name(site_name);
      }
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "GetUserByUsername failed: " << e.what();
    return false;
  }
}

bool UserDao::GetById(const std::string &user_id, UserInfo &user) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClUserInfo];
    const auto doc =
        collection.find_one(make_document(kvp(kKeyId, bsoncxx::oid(user_id))));
    if (!doc) {
      return false;
    }
    ApplyUserDocument(doc->view(), user);
    // site_name 从 site_info join 填充（旧快照仅在查不到时兜底）
    if (!user.site_id().empty()) {
      std::string site_name;
      if (site_dao_.GetName(user.site_id(), site_name)) {
        user.set_site_name(site_name);
      }
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "GetUserById failed: " << e.what();
    return false;
  }
}

bool UserDao::List(ListUsersHttpResponse &response) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClUserInfo];
    auto cursor = collection.find({});
    for (const auto &doc : cursor) {
      UserInfo user;
      ApplyUserDocument(doc, user);
      *response.add_users() = std::move(user);
    }
    // site_name 从 site_info join 填充（旧快照仅在查不到时兜底）
    const auto site_names = site_dao_.GetSiteNameMap();
    FillSiteNamesFromMap(response.mutable_users(), site_names);
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "ListUsers failed: " << e.what();
    return false;
  }
}

bool UserDao::Update(const UpdateUserHttpRequest &request,
                     const std::optional<std::string> &password_hash) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClUserInfo];
    bsoncxx::builder::basic::document update_fields{};
    if (password_hash.has_value()) {
      update_fields.append(kvp(kKeyPasswordHash, *password_hash));
    }
    if (request.has_role()) {
      update_fields.append(kvp(kKeyUserRole, UserRoleToString(request.role())));
    }
    if (request.has_site_id()) {
      update_fields.append(kvp(kKeySiteId, request.site_id()));
    }
    if (update_fields.view().empty()) {
      return true;
    }
    const auto filter = make_document(kvp(kKeyId, bsoncxx::oid(request.id())));
    const auto update = make_document(kvp("$set", update_fields.extract()));
    const auto result = collection.update_one(filter.view(), update.view());
    return result && result->matched_count() > 0;
  } catch (const std::exception &e) {
    LOG(ERROR) << "UpdateUser failed: " << e.what();
    return false;
  }
}

bool UserDao::Delete(const std::string &user_id) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClUserInfo];
    const auto result = collection.delete_one(
        make_document(kvp(kKeyId, bsoncxx::oid(user_id))));
    return result && result->deleted_count() > 0;
  } catch (const std::exception &e) {
    LOG(ERROR) << "DeleteUser failed: " << e.what();
    return false;
  }
}

}  // namespace greenseer
