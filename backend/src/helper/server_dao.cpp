#include "server_dao.hpp"

#include "mongodb_constants.hpp"

using bsoncxx::builder::basic::kvp;
using bsoncxx::builder::basic::make_document;

namespace greenseer {

namespace {

constexpr std::string_view kKeyServerName = "name";
constexpr std::string_view kKeyServerDescription = "description";
constexpr std::string_view kKeyServerIp = "ip";

void ApplyServerDocument(const bsoncxx::document::view &doc, ServerInfo &info) {
  info.set_id(doc[kKeyId].get_oid().value.to_string());
  info.set_name(doc[kKeyServerName].get_string().value);
  auto iter = doc.find(kKeyServerDescription);
  if (iter != doc.end()) {
    info.set_description(iter->get_string().value);
  }
  iter = doc.find(kKeyServerIp);
  if (iter != doc.end()) {
    info.set_ip(iter->get_string().value);
  }
  iter = doc.find(kKeySiteId);
  if (iter != doc.end()) {
    info.set_site_id(iter->get_string().value);
  }
  iter = doc.find(kKeySiteName);
  if (iter != doc.end()) {
    info.set_site_name(iter->get_string().value);
  }
}

}  // namespace

ServerDao::ServerDao(mongocxx::pool &pool) : pool_(pool) {
  try {
    auto client = pool_.acquire();
    auto server_collection = (*client)[kDbNecessi][kClServerInfo];
    server_collection.create_index(make_document(kvp(kKeyServerIp, 1)),
                                   mongocxx::options::index{}.unique(true));
  } catch (const std::exception &e) {
    LOG(ERROR) << "Create index failed: " << e.what();
  }
}

bool ServerDao::List(ListServersHttpResponse &response,
                     std::optional<std::string_view> site_id) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClServerInfo];

    bsoncxx::document::view_or_value filter = {};
    bsoncxx::builder::basic::document site_filter{};
    if (site_id.has_value() && !site_id->empty()) {
      site_filter.append(kvp(kKeySiteId, std::string(*site_id)));
      filter = site_filter.view();
    }

    auto cursor = collection.find(filter);
    for (const auto &doc : cursor) {
      ServerInfo server;
      ApplyServerDocument(doc, server);
      *response.add_servers() = std::move(server);
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "ListServers failed: " << e.what();
    return false;
  }
}

bool ServerDao::Create(const CreateServerHttpRequest &request,
                       const std::string &site_name,
                       CreateServerHttpResponse &response) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClServerInfo];

    const auto existing =
        collection.find_one(make_document(kvp(kKeyServerIp, request.ip())));
    if (existing) {
      response.set_message("该IP已存在");
      return false;
    }

    bsoncxx::builder::basic::document to_insert{};
    to_insert.append(kvp(kKeyServerName, request.name()));
    to_insert.append(kvp(kKeyServerIp, request.ip()));
    to_insert.append(kvp(kKeySiteId, request.site_id()));
    to_insert.append(kvp(kKeySiteName, site_name));
    if (request.has_description()) {
      to_insert.append(kvp(kKeyServerDescription, request.description()));
    }

    auto result = collection.insert_one(to_insert.view());
    if (!result || result->result().inserted_count() == 0) {
      response.set_message("插入新服务器失败");
      return false;
    }
    response.set_id(result->inserted_id().get_oid().value.to_string());
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "CreateServer failed: " << e.what();
    response.set_message("插入新服务器失败");
    return false;
  }
}

bool ServerDao::Delete(const DeleteServerHttpRequest &request,
                       DeleteServerHttpResponse &response) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClServerInfo];
    const auto result = collection.delete_one(
        make_document(kvp(kKeyId, bsoncxx::oid(request.id()))));
    if (!result || result->deleted_count() == 0) {
      response.set_message("服务器不存在");
      return false;
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "DeleteServer failed: " << e.what();
    response.set_message("删除服务器失败");
    return false;
  }
}

bool ServerDao::GetById(const std::string &server_id, ServerInfo &info) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClServerInfo];
    const auto doc = collection.find_one(
        make_document(kvp(kKeyId, bsoncxx::oid(server_id))));
    if (!doc) {
      return false;
    }
    ApplyServerDocument(doc->view(), info);
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "GetServer failed: " << e.what();
    return false;
  }
}

}  // namespace greenseer
