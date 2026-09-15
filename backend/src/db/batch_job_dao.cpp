#include "batch_job_dao.hpp"

#include <absl/log/log.h>
#include <crow/json.h>

#include <algorithm>
#include <bsoncxx/builder/basic/array.hpp>
#include <bsoncxx/builder/basic/document.hpp>
#include <chrono>
#include <cstdint>
#include <exception>
#include <string>
#include <string_view>
#include <vector>

#include "auth/auth_context.hpp"
#include "batch_http.pb.h"
#include "bsoncxx/builder/basic/array-fwd.hpp"
#include "bsoncxx/builder/basic/document-fwd.hpp"
#include "bsoncxx/document/view-fwd.hpp"
#include "bsoncxx/oid-fwd.hpp"
#include "bsoncxx/types-fwd.hpp"
#include "bsoncxx/types.hpp"
#include "mongocxx/options/find-fwd.hpp"
#include "mongocxx/options/find_one_and_update-fwd.hpp"
#include "mongocxx/options/find_one_common_options-fwd.hpp"
#include "mongocxx/pool-fwd.hpp"
#include "mongodb_constants.hpp"

using bsoncxx::builder::basic::kvp;
using bsoncxx::builder::basic::make_array;
using bsoncxx::builder::basic::make_document;

namespace greenseer {

namespace {

constexpr std::string_view kKeyJobId = "job_id";
constexpr std::string_view kKeyCreator = "creator";
constexpr std::string_view kKeyCreatorName = "creator_name";
constexpr std::string_view kKeyType = "type";
constexpr std::string_view kKeyState = "state";
constexpr std::string_view kKeyCreatedAt = "created_at";
constexpr std::string_view kKeyStartedAt = "started_at";
constexpr std::string_view kKeyFinishedAt = "finished_at";
constexpr std::string_view kKeySiteIds = "site_ids";
constexpr std::string_view kKeyParams = "params";
constexpr std::string_view kKeyTotalCount = "total_count";
constexpr std::string_view kKeySuccessCount = "success_count";
constexpr std::string_view kKeyFailedCount = "failed_count";
constexpr std::string_view kKeyItems = "items";
constexpr std::string_view kKeyTargetId = "target_id";
constexpr std::string_view kKeyTargetName = "target_name";
constexpr std::string_view kKeyContainerId = "container_id";
constexpr std::string_view kKeyServerId = "server_id";
constexpr std::string_view kKeyMessage = "message";
constexpr std::string_view kKeyEnv = "env";
constexpr std::string_view kKeyEntrypoint = "entrypoint";
constexpr std::string_view kKeyVolumes = "volumes";

int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

std::string GetString(const bsoncxx::document::view &doc,
                      std::string_view key) {
  auto iter = doc.find(key);
  if (iter == doc.end() || iter->type() != bsoncxx::type::k_string) {
    return {};
  }
  return std::string(iter->get_string().value);
}

int64_t GetDateMs(const bsoncxx::document::view &doc, std::string_view key) {
  auto iter = doc.find(key);
  if (iter == doc.end() || iter->type() != bsoncxx::type::k_date) {
    return 0;
  }
  return iter->get_date().value.count();
}

int32_t GetInt32(const bsoncxx::document::view &doc, std::string_view key) {
  auto iter = doc.find(key);
  if (iter == doc.end() || iter->type() != bsoncxx::type::k_int32) {
    return 0;
  }
  return iter->get_int32().value;
}

void ParseStringArray(const bsoncxx::document::view &doc, std::string_view key,
                      std::vector<std::string> &out) {
  auto iter = doc.find(key);
  if (iter == doc.end() || iter->type() != bsoncxx::type::k_array) {
    return;
  }
  for (const auto &elem : iter->get_array().value) {
    if (elem.type() == bsoncxx::type::k_string) {
      out.emplace_back(elem.get_string().value);
    }
  }
}

BatchItemDoc ParseItem(const bsoncxx::document::view &doc) {
  BatchItemDoc item;
  item.target_id = GetString(doc, kKeyTargetId);
  item.target_name = GetString(doc, kKeyTargetName);
  item.container_id = GetString(doc, kKeyContainerId);
  item.server_id = GetString(doc, kKeyServerId);
  item.site_id = GetString(doc, kKeySiteId);
  item.state = GetString(doc, kKeyState);
  item.message = GetString(doc, kKeyMessage);
  ParseStringArray(doc, kKeyEnv, item.env);
  ParseStringArray(doc, kKeyEntrypoint, item.entrypoint);
  ParseStringArray(doc, kKeyVolumes, item.volumes);
  item.started_at = GetDateMs(doc, kKeyStartedAt);
  item.finished_at = GetDateMs(doc, kKeyFinishedAt);
  return item;
}

BatchJobDoc ParseJob(const bsoncxx::document::view &doc) {
  BatchJobDoc job;
  job.job_id = GetString(doc, kKeyJobId);
  job.creator = GetString(doc, kKeyCreator);
  job.creator_name = GetString(doc, kKeyCreatorName);
  job.type = GetString(doc, kKeyType);
  job.state = GetString(doc, kKeyState);
  job.created_at = GetDateMs(doc, kKeyCreatedAt);
  job.started_at = GetDateMs(doc, kKeyStartedAt);
  job.finished_at = GetDateMs(doc, kKeyFinishedAt);
  job.params = GetString(doc, kKeyParams);
  job.total_count = GetInt32(doc, kKeyTotalCount);
  job.success_count = GetInt32(doc, kKeySuccessCount);
  job.failed_count = GetInt32(doc, kKeyFailedCount);
  auto site_ids_iter = doc.find(kKeySiteIds);
  if (site_ids_iter != doc.end() &&
      site_ids_iter->type() == bsoncxx::type::k_array) {
    for (const auto &elem : site_ids_iter->get_array().value) {
      if (elem.type() == bsoncxx::type::k_string) {
        job.site_ids.emplace_back(elem.get_string().value);
      }
    }
  }
  auto items_iter = doc.find(kKeyItems);
  if (items_iter != doc.end() && items_iter->type() == bsoncxx::type::k_array) {
    for (const auto &elem : items_iter->get_array().value) {
      if (elem.type() == bsoncxx::type::k_document) {
        job.items.push_back(ParseItem(elem.get_document().value));
      }
    }
  }
  return job;
}

void AppendItemDoc(bsoncxx::builder::basic::array &array,
                   const BatchItemDoc &item) {
  bsoncxx::builder::basic::array env;
  for (const auto &entry : item.env) {
    env.append(entry);
  }
  bsoncxx::builder::basic::array entrypoint;
  for (const auto &entry : item.entrypoint) {
    entrypoint.append(entry);
  }
  bsoncxx::builder::basic::array volumes;
  for (const auto &entry : item.volumes) {
    volumes.append(entry);
  }
  array.append(make_document(
      kvp(kKeyTargetId, item.target_id), kvp(kKeyTargetName, item.target_name),
      kvp(kKeyContainerId, item.container_id),
      kvp(kKeyServerId, item.server_id), kvp(kKeySiteId, item.site_id),
      kvp(kKeyState, item.state), kvp(kKeyMessage, item.message),
      kvp(kKeyEnv, env.extract()), kvp(kKeyEntrypoint, entrypoint.extract()),
      kvp(kKeyVolumes, volumes.extract()),
      kvp(kKeyStartedAt,
          bsoncxx::types::b_date{std::chrono::milliseconds{item.started_at}}),
      kvp(kKeyFinishedAt, bsoncxx::types::b_date{
                              std::chrono::milliseconds{item.finished_at}})));
}

void FillSummary(const BatchJobDoc &job, BatchJobSummaryHttp *summary) {
  summary->set_job_id(job.job_id);
  summary->set_type(job.type);
  summary->set_state(job.state);
  summary->set_creator_name(job.creator_name);
  summary->set_created_at(job.created_at);
  summary->set_finished_at(job.finished_at);
  summary->set_total_count(job.total_count);
  summary->set_success_count(job.success_count);
  summary->set_failed_count(job.failed_count);
}

// 终止权限（前端按钮显隐与后端接口共用口径）：活跃任务且
// 当前用户为管理员或任务创建者
void FillCanCancel(BatchJobSummaryHttp *summary, const BatchJobDoc &job,
                   const AuthContext &auth) {
  const bool active =
      job.state == kBatchJobPending || job.state == kBatchJobRunning;
  summary->set_can_cancel(active &&
                          (auth.IsAdmin() || auth.user_id == job.creator));
}

void FillItem(const BatchItemDoc &item, int32_t index, BatchItemHttp *proto) {
  proto->set_index(index);
  proto->set_target_id(item.target_id);
  proto->set_target_name(item.target_name);
  proto->set_container_id(item.container_id);
  proto->set_state(item.state);
  proto->set_message(item.message);
  proto->set_started_at(item.started_at);
  proto->set_finished_at(item.finished_at);
}

}  // namespace

std::string BatchJobParams::ToJson() const {
  crow::json::wvalue params;
  params["version"] = version;
  params["is_local"] = is_local;
  params["use_local_image"] = use_local_image;
  return params.dump();
}

bool BatchJobParams::FromJson(const std::string &json, BatchJobParams &out) {
  crow::json::rvalue root;
  try {
    root = crow::json::load(json);
  } catch (const std::exception &e) {
    LOG(ERROR) << "BatchJobParams parse failed: " << e.what();
    return false;
  }
  if (root.t() != crow::json::type::Object) {
    return false;
  }
  if (root.has("version")) {
    out.version = root["version"].s();
  }
  if (root.has("is_local")) {
    out.is_local = root["is_local"].b();
  }
  if (root.has("use_local_image")) {
    out.use_local_image = root["use_local_image"].b();
  }
  return true;
}

BatchJobDao::BatchJobDao(mongocxx::pool &pool) : pool_(pool) {}

bool BatchJobDao::Insert(const BatchJobDoc &job, std::string &job_id) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClBatchJob];

    bsoncxx::builder::basic::array items;
    for (const auto &item : job.items) {
      AppendItemDoc(items, item);
    }
    bsoncxx::builder::basic::array site_ids;
    for (const auto &site_id : job.site_ids) {
      site_ids.append(site_id);
    }

    const bsoncxx::oid oid = bsoncxx::oid{};
    job_id = job.job_id.empty() ? oid.to_string() : job.job_id;
    const auto record = make_document(
        kvp(kKeyId, oid), kvp(kKeyJobId, job_id), kvp(kKeyCreator, job.creator),
        kvp(kKeyCreatorName, job.creator_name), kvp(kKeyType, job.type),
        kvp(kKeyState, job.state),
        kvp(kKeyCreatedAt,
            bsoncxx::types::b_date{std::chrono::milliseconds{job.created_at}}),
        kvp(kKeyStartedAt,
            bsoncxx::types::b_date{std::chrono::milliseconds{job.started_at}}),
        kvp(kKeyFinishedAt,
            bsoncxx::types::b_date{std::chrono::milliseconds{job.finished_at}}),
        kvp(kKeySiteIds, site_ids.extract()), kvp(kKeyParams, job.params),
        kvp(kKeyTotalCount, job.total_count),
        kvp(kKeySuccessCount, job.success_count),
        kvp(kKeyFailedCount, job.failed_count),
        kvp(kKeyItems, items.extract()));
    const auto result = collection.insert_one(record.view());
    return result && result->result().inserted_count() > 0;
  } catch (const std::exception &e) {
    LOG(ERROR) << "InsertBatchJob failed: " << e.what();
    return false;
  }
}

// NOLINTBEGIN(bugprone-easily-swappable-parameters)
bool BatchJobDao::List(const AuthContext &auth, int32_t page_size,
                       int32_t page_offset, ListBatchJobsHttpResponse &res) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClBatchJob];

    bsoncxx::builder::basic::document filter{};
    if (!auth.IsAdmin()) {
      const std::string site_id =
          auth.site_id.has_value() ? *auth.site_id : std::string{};
      filter.append(
          kvp(kKeySiteIds, make_document(kvp("$in", make_array(site_id)))));
    }

    mongocxx::options::find options;
    options.sort(make_document(kvp(kKeyCreatedAt, -1), kvp(kKeyId, -1)));
    options.skip(page_offset);
    options.limit(page_size);
    options.projection(make_document(kvp(kKeyItems, 0)));

    res.set_total_count(collection.count_documents(filter.view()));
    auto cursor = collection.find(filter.view(), options);
    for (const auto &doc : cursor) {
      const BatchJobDoc job = ParseJob(doc);
      auto *summary = res.add_jobs();
      FillSummary(job, summary);
      FillCanCancel(summary, job, auth);
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "ListBatchJobs failed: " << e.what();
    return false;
  }
}
// NOLINTEND(bugprone-easily-swappable-parameters)

BatchJobDao::GetResult BatchJobDao::Get(const std::string &job_id,
                                        const AuthContext &auth,
                                        GetBatchJobHttpResponse &res) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClBatchJob];

    auto maybe_doc = collection.find_one(make_document(kvp(kKeyJobId, job_id)));
    if (!maybe_doc) {
      return GetResult::kNotFound;
    }
    const BatchJobDoc job = ParseJob(maybe_doc->view());
    if (!auth.IsAdmin()) {
      const std::string site_id =
          auth.site_id.has_value() ? *auth.site_id : std::string{};
      const bool visible = std::find(job.site_ids.begin(), job.site_ids.end(),
                                     site_id) != job.site_ids.end();
      if (!visible) {
        return GetResult::kForbidden;
      }
    }

    FillSummary(job, res.mutable_job()->mutable_summary());
    FillCanCancel(res.mutable_job()->mutable_summary(), job, auth);
    for (int32_t i = 0; i < static_cast<int32_t>(job.items.size()); ++i) {
      FillItem(job.items[i], i, res.mutable_job()->add_items());
    }
    return GetResult::kOk;
  } catch (const std::exception &e) {
    LOG(ERROR) << "GetBatchJob failed: " << e.what();
    return GetResult::kNotFound;
  }
}

bool BatchJobDao::ClaimNextPending(BatchJobDoc &job) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClBatchJob];

    const auto filter =
        make_document(kvp(kKeyState, std::string(kBatchJobPending)));
    const auto update = make_document(kvp(
        "$set", make_document(kvp(kKeyState, std::string(kBatchJobRunning)),
                              kvp(kKeyStartedAt,
                                  bsoncxx::types::b_date{
                                      std::chrono::milliseconds{NowMs()}}))));
    mongocxx::options::find_one_and_update options;
    options.sort(make_document(kvp(kKeyCreatedAt, 1)));
    options.return_document(mongocxx::options::return_document::k_after);
    auto maybe_doc =
        collection.find_one_and_update(filter.view(), update.view(), options);
    if (!maybe_doc) {
      return false;
    }
    job = ParseJob(maybe_doc->view());
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "ClaimNextPendingBatchJob failed: " << e.what();
    return false;
  }
}

// NOLINTBEGIN(bugprone-easily-swappable-parameters)
bool BatchJobDao::UpdateItem(const std::string &job_id, int32_t index,
                             const std::string &state,
                             const std::string &message, int64_t started_at,
                             int64_t finished_at) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClBatchJob];

    const std::string item_prefix =
        std::string(kKeyItems) + "." + std::to_string(index) + ".";
    bsoncxx::builder::basic::document set{};
    set.append(kvp(item_prefix + std::string(kKeyState), state));
    set.append(kvp(item_prefix + std::string(kKeyMessage), message));
    set.append(
        kvp(item_prefix + std::string(kKeyStartedAt),
            bsoncxx::types::b_date{std::chrono::milliseconds{started_at}}));
    set.append(
        kvp(item_prefix + std::string(kKeyFinishedAt),
            bsoncxx::types::b_date{std::chrono::milliseconds{finished_at}}));

    bsoncxx::builder::basic::document inc{};
    if (state == kBatchItemSuccess || state == kBatchItemPartial) {
      inc.append(kvp(kKeySuccessCount, 1));
    } else if (state == kBatchItemFailed) {
      inc.append(kvp(kKeyFailedCount, 1));
    }

    bsoncxx::builder::basic::document update{};
    update.append(kvp("$set", set.extract()));
    if (!inc.view().empty()) {
      update.append(kvp("$inc", inc.extract()));
    }
    auto result = collection.update_one(make_document(kvp(kKeyJobId, job_id)),
                                        update.view());
    return result && result->modified_count() > 0;
  } catch (const std::exception &e) {
    LOG(ERROR) << "UpdateBatchItem failed: " << e.what();
    return false;
  }
}
// NOLINTEND(bugprone-easily-swappable-parameters)

bool BatchJobDao::Finish(const std::string &job_id, const std::string &state) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClBatchJob];

    auto result = collection.update_one(
        make_document(kvp(kKeyJobId, job_id)),
        make_document(
            kvp("$set",
                make_document(kvp(kKeyState, state),
                              kvp(kKeyFinishedAt,
                                  bsoncxx::types::b_date{
                                      std::chrono::milliseconds{NowMs()}})))));
    return result && result->modified_count() > 0;
  } catch (const std::exception &e) {
    LOG(ERROR) << "FinishBatchJob failed: " << e.what();
    return false;
  }
}

// NOLINTBEGIN(bugprone-easily-swappable-parameters)
bool BatchJobDao::GetState(const std::string &job_id, std::string &state,
                           std::string &creator) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClBatchJob];
    auto maybe_doc = collection.find_one(make_document(kvp(kKeyJobId, job_id)));
    if (!maybe_doc) {
      return false;
    }
    state = GetString(maybe_doc->view(), kKeyState);
    creator = GetString(maybe_doc->view(), kKeyCreator);
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "GetBatchJobState failed: " << e.what();
    return false;
  }
}
// NOLINTEND(bugprone-easily-swappable-parameters)

bool BatchJobDao::MarkCancelled(const std::string &job_id) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClBatchJob];

    // 只读仍为 pending 的任务；被认领（state=running）后由 executor 的
    // 取消旗标路径处理
    auto maybe_doc = collection.find_one(make_document(
        kvp(kKeyJobId, job_id), kvp(kKeyState, std::string(kBatchJobPending))));
    if (!maybe_doc) {
      return false;
    }
    const BatchJobDoc job = ParseJob(maybe_doc->view());
    int32_t cancelled_count = 0;
    bsoncxx::builder::basic::array items;
    for (const auto &item : job.items) {
      BatchItemDoc rewritten = item;
      if (rewritten.state == kBatchItemPending) {
        rewritten.state = std::string(kBatchItemFailed);
        rewritten.message = "任务已取消";
        rewritten.finished_at = NowMs();
        if (rewritten.started_at == 0) {
          rewritten.started_at = rewritten.finished_at;
        }
        ++cancelled_count;
      }
      AppendItemDoc(items, rewritten);
    }
    // 原子过滤 state=pending 再更新：认领竞态下不覆盖 executor 的
    // running 状态（那部分 item 由取消旗标中止）
    bsoncxx::builder::basic::document set{};
    set.append(kvp(kKeyState, std::string(kBatchJobCancelled)));
    set.append(kvp(kKeyFinishedAt,
                   bsoncxx::types::b_date{std::chrono::milliseconds{NowMs()}}));
    set.append(kvp(kKeyItems, items.extract()));
    bsoncxx::builder::basic::document update{};
    update.append(kvp("$set", set.extract()));
    if (cancelled_count > 0) {
      update.append(
          kvp("$inc", make_document(kvp(kKeyFailedCount, cancelled_count))));
    }
    auto result = collection.update_one(
        make_document(kvp(kKeyJobId, job_id),
                      kvp(kKeyState, std::string(kBatchJobPending))),
        update.view());
    return result && result->modified_count() > 0;
  } catch (const std::exception &e) {
    LOG(ERROR) << "MarkCancelledBatchJob failed: " << e.what();
    return false;
  }
}

void BatchJobDao::MarkRunningInterrupted() {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClBatchJob];

    auto cursor = collection.find(
        make_document(kvp(kKeyState, std::string(kBatchJobRunning))));
    for (const auto &doc : cursor) {
      const auto job_id = GetString(doc, kKeyJobId);
      const BatchJobDoc job = ParseJob(doc);
      bsoncxx::builder::basic::array items;
      for (const auto &item : job.items) {
        BatchItemDoc rewritten = item;
        if (rewritten.state == kBatchItemRunning ||
            rewritten.state == kBatchItemPending) {
          rewritten.state = kBatchItemFailed;
          rewritten.message = "后端重启，任务中断";
          rewritten.finished_at = NowMs();
          if (rewritten.started_at == 0) {
            rewritten.started_at = rewritten.finished_at;
          }
        }
        AppendItemDoc(items, rewritten);
      }
      collection.update_one(
          make_document(kvp(kKeyJobId, job_id)),
          make_document(kvp(
              "$set",
              make_document(kvp(kKeyState, std::string(kBatchJobInterrupted)),
                            kvp(kKeyFinishedAt,
                                bsoncxx::types::b_date{
                                    std::chrono::milliseconds{NowMs()}}),
                            kvp(kKeyItems, items.extract())))));
      LOG(INFO) << "Marked interrupted batch job: " << job_id;
    }
  } catch (const std::exception &e) {
    LOG(ERROR) << "MarkRunningInterrupted failed: " << e.what();
  }
}

void BatchJobDao::DeleteOlderThan(int64_t before_ms) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClBatchJob];
    const auto result = collection.delete_many(make_document(
        kvp(kKeyCreatedAt,
            bsoncxx::types::b_date{std::chrono::milliseconds{before_ms}})));
    if (result && result->deleted_count() > 0) {
      LOG(INFO) << "Deleted old batch jobs: " << result->deleted_count();
    }
  } catch (const std::exception &e) {
    LOG(ERROR) << "DeleteOlderThanBatchJobs failed: " << e.what();
  }
}

}  // namespace greenseer
