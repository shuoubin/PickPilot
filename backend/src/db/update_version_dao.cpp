#include "update_version_dao.hpp"

#include <absl/log/log.h>

#include <bsoncxx/builder/basic/array.hpp>
#include <bsoncxx/builder/basic/document.hpp>
#include <chrono>
#include <exception>
#include <string>
#include <string_view>

#include "bsoncxx/builder/basic/array-fwd.hpp"
#include "bsoncxx/builder/basic/document-fwd.hpp"
#include "bsoncxx/oid-fwd.hpp"
#include "bsoncxx/oid.hpp"
#include "bsoncxx/types-fwd.hpp"
#include "mongocxx/options/find-fwd.hpp"
#include "mongocxx/pool-fwd.hpp"
#include "mongodb_constants.hpp"
#include "workstation_http.pb.h"

using bsoncxx::builder::basic::array;
using bsoncxx::builder::basic::kvp;
using bsoncxx::builder::basic::make_document;

namespace greenseer {

namespace {

constexpr std::string_view kKeyWorkstationId = "workstation_id";
constexpr std::string_view kKeyUpdateVersion = "version";
constexpr std::string_view kKeyUpdateTime = "update_time";
constexpr std::string_view kKeyUpdateContainerName = "container_name";
constexpr std::string_view kKeyUpdateImage = "image";
constexpr std::string_view kKeyUpdatePreviousVersion = "previous_version";

}  // namespace

UpdateVersionDao::UpdateVersionDao(mongocxx::pool &pool) : pool_(pool) {}

bool UpdateVersionDao::Insert(const std::string &workstation_id,
                              const std::string &version,
                              const std::string &container_name,
                              const std::string &image,
                              const std::string &previous_version) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClUpdateVersion];

    const auto record = make_document(
        kvp(kKeyWorkstationId, workstation_id), kvp(kKeyUpdateVersion, version),
        kvp(kKeyUpdateTime,
            bsoncxx::types::b_date{std::chrono::system_clock::now()}),
        kvp(kKeyUpdateContainerName, container_name),
        kvp(kKeyUpdateImage, image),
        kvp(kKeyUpdatePreviousVersion, previous_version));
    const auto result = collection.insert_one(record.view());
    return result && result->result().inserted_count() > 0;
  } catch (const std::exception &e) {
    LOG(ERROR) << "InsertUpdateVersion failed: " << e.what();
    return false;
  }
}

bool UpdateVersionDao::List(const QueryUpdateVersionRequest &request,
                            QueryUpdateVersionResponse &response) {
  try {
    auto client = pool_.acquire();
    auto db_necessi = (*client)[kDbNecessi];
    auto collection = db_necessi[kClUpdateVersion];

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
    if (!request.workstation_id().empty()) {
      filter.append(kvp(kKeyWorkstationId, request.workstation_id()));
    } else if (!request.site_id().empty()) {
      // 场地过滤：先查该场地全部工位 id，再 $in（与旧版实现一致）
      array workstation_ids;
      auto cl_workstation_info = db_necessi[kClWorkstationInfo];
      auto cursor = cl_workstation_info.find(
          make_document(kvp(kKeySiteId, request.site_id())).view());
      for (const auto &doc : cursor) {
        auto iter = doc.find(kKeyWorkstationId);
        if (iter != doc.end() && iter->type() == bsoncxx::type::k_string) {
          workstation_ids.append(iter->get_string().value);
        }
      }
      filter.append(kvp(kKeyWorkstationId,
                        make_document(kvp("$in", workstation_ids.extract()))));
    }

    mongocxx::options::find options;
    options.sort(make_document(kvp(kKeyUpdateTime, -1), kvp(kKeyId, -1)));
    options.skip(request.page_offset());
    options.limit(request.page_size());
    options.projection(make_document(kvp(kKeyUpdateImage, 0)));

    response.set_total_count(collection.count_documents(filter.view()));
    auto cursor = collection.find(filter.view(), options);
    for (const auto &doc : cursor) {
      auto *record = response.add_records();
      auto id_iter = doc.find(kKeyId);
      if (id_iter != doc.end() && id_iter->type() == bsoncxx::type::k_oid) {
        record->set_id(id_iter->get_oid().value.to_string());
      }
      record->set_workstation_id(
          std::string(doc[kKeyWorkstationId].get_string().value));
      record->set_version(
          std::string(doc[kKeyUpdateVersion].get_string().value));
      record->set_update_time(doc[kKeyUpdateTime].get_date().value.count());
      record->set_container_name(
          std::string(doc[kKeyUpdateContainerName].get_string().value));
      record->set_previous_version(
          std::string(doc[kKeyUpdatePreviousVersion].get_string().value));
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "ListUpdateVersions failed: " << e.what();
    return false;
  }
}

}  // namespace greenseer
