#include "agent_update_dao.hpp"

#include <absl/log/log.h>

#include <bsoncxx/builder/basic/array.hpp>
#include <bsoncxx/builder/basic/document.hpp>
#include <chrono>
#include <exception>
#include <string>
#include <string_view>

#include "bsoncxx/builder/basic/document-fwd.hpp"
#include "bsoncxx/types-fwd.hpp"
#include "bsoncxx/types.hpp"
#include "mongocxx/options/find-fwd.hpp"
#include "mongocxx/pool-fwd.hpp"
#include "mongodb_constants.hpp"
#include "server_http.pb.h"

using bsoncxx::builder::basic::array;
using bsoncxx::builder::basic::kvp;
using bsoncxx::builder::basic::make_document;

namespace greenseer {

namespace {

constexpr std::string_view kKeyServerId = "server_id";
constexpr std::string_view kKeyUpdateVersion = "version";
constexpr std::string_view kKeyUpdateTime = "update_time";
constexpr std::string_view kKeyPreviousVersion = "previous_version";
constexpr std::string_view kKeyResult = "result";
constexpr std::string_view kKeyConfigOverrides = "config_overrides";

constexpr std::string_view kResultAcknowledged = "acknowledged";

}  // namespace

AgentUpdateDao::AgentUpdateDao(mongocxx::pool &pool) : pool_(pool) {}

bool AgentUpdateDao::Insert(const std::string &server_id,
                            const std::string &version,
                            const std::string &previous_version,
                            const std::string &config_overrides) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClAgentUpdateVersion];

    const auto record = make_document(
        kvp(kKeyServerId, server_id), kvp(kKeyUpdateVersion, version),
        kvp(kKeyUpdateTime,
            bsoncxx::types::b_date{std::chrono::system_clock::now()}),
        kvp(kKeyPreviousVersion, previous_version),
        kvp(kKeyResult, kResultAcknowledged),
        kvp(kKeyConfigOverrides, config_overrides));
    const auto result = collection.insert_one(record.view());
    return result && result->result().inserted_count() > 0;
  } catch (const std::exception &e) {
    LOG(ERROR) << "InsertAgentUpdateVersion failed: " << e.what();
    return false;
  }
}

bool AgentUpdateDao::List(const QueryAgentUpdateVersionRequest &request,
                          QueryAgentUpdateVersionResponse &response) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClAgentUpdateVersion];

    bsoncxx::builder::basic::document time_filter{};
    if (request.start_time() > 0) {
      time_filter.append(
          kvp("$gte", bsoncxx::types::b_date{
                          std::chrono::milliseconds{request.start_time()}}));
    }
    if (request.end_time() > 0) {
      time_filter.append(
          kvp("$lte", bsoncxx::types::b_date{
                          std::chrono::milliseconds{request.end_time()}}));
    }

    bsoncxx::builder::basic::document filter{};
    if (!time_filter.view().empty()) {
      filter.append(kvp(kKeyUpdateTime, time_filter.extract()));
    }
    if (!request.server_id().empty()) {
      filter.append(kvp(kKeyServerId, request.server_id()));
    } else if (!request.site_id().empty()) {
      // 场地过滤：先查该场地全部服务器 id，再 $in（与工位更新记录一致；
      // server_info._id 为 ObjectId，agent_update_version 存其 hex 字符串）
      array server_ids;
      auto cl_server_info = (*client)[kDbNecessi][kClServerInfo];
      auto server_cursor = cl_server_info.find(
          make_document(kvp(kKeySiteId, request.site_id())).view());
      for (const auto &server_doc : server_cursor) {
        server_ids.append(server_doc[kKeyId].get_oid().value.to_string());
      }
      filter.append(
          kvp(kKeyServerId, make_document(kvp("$in", server_ids.extract()))));
    }

    mongocxx::options::find options;
    options.sort(make_document(kvp(kKeyUpdateTime, -1), kvp(kKeyId, -1)));
    options.skip(request.page_offset());
    options.limit(request.page_size());

    response.set_total_count(collection.count_documents(filter.view()));
    auto cursor = collection.find(filter.view(), options);
    for (const auto &doc : cursor) {
      auto *record = response.add_records();
      auto id_iter = doc.find(kKeyId);
      if (id_iter != doc.end() && id_iter->type() == bsoncxx::type::k_oid) {
        record->set_id(id_iter->get_oid().value.to_string());
      }
      record->set_server_id(std::string(doc[kKeyServerId].get_string().value));
      record->set_version(
          std::string(doc[kKeyUpdateVersion].get_string().value));
      record->set_update_time(doc[kKeyUpdateTime].get_date().value.count());
      record->set_previous_version(
          std::string(doc[kKeyPreviousVersion].get_string().value));
      record->set_result(std::string(doc[kKeyResult].get_string().value));
      record->set_config_overrides(
          std::string(doc[kKeyConfigOverrides].get_string().value));
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "ListAgentUpdateVersions failed: " << e.what();
    return false;
  }
}

}  // namespace greenseer
