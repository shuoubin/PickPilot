#include "device_dao.hpp"

#include <absl/log/log.h>

#include <cstdint>
#include <exception>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "bsoncxx/builder/basic/document-fwd.hpp"
#include "bsoncxx/builder/basic/document.hpp"
#include "bsoncxx/builder/basic/kvp.hpp"
#include "bsoncxx/document/view-fwd.hpp"
#include "bsoncxx/document/view_or_value.hpp"
#include "bsoncxx/oid-fwd.hpp"
#include "bsoncxx/oid.hpp"
#include "bsoncxx/types.hpp"
#include "device_http.pb.h"
#include "mongocxx/options/index.hpp"
#include "mongocxx/pool-fwd.hpp"
#include "mongodb_constants.hpp"
#include "time/timestamp.hpp"
#include "util/crypto.hpp"

using bsoncxx::builder::basic::kvp;
using bsoncxx::builder::basic::make_document;

namespace greenseer {

namespace {

constexpr std::string_view kKeyDeviceName = "device_name";
constexpr std::string_view kKeyDeviceType = "device_type";
constexpr std::string_view kKeyEkPubSha = "ek_pub_sha";
constexpr std::string_view kKeyEkPub = "ek_pub";
constexpr std::string_view kKeyFanucId = "necessi_fanuc_id";
constexpr std::string_view kKeyUpdatedAt = "updated_at";

void ApplyDeviceDocument(const bsoncxx::document::view &doc,
                         DeviceInfo &device) {
  device.set_id(doc[kKeyId].get_oid().value.to_string());
  device.set_device_name(doc[kKeyDeviceName].get_string().value);
  device.set_device_type(
      static_cast<DeviceType>(doc[kKeyDeviceType].get_int32().value));
  auto iter = doc.find(kKeyEkPubSha);
  if (iter != doc.end()) {
    device.set_ek_pub_sha(iter->get_string().value);
  }
  iter = doc.find(kKeyEkPub);
  if (iter != doc.end()) {
    device.set_ek_pub(iter->get_string().value);
  }
  iter = doc.find(kKeyFanucId);
  if (iter != doc.end()) {
    device.set_necessi_fanuc_id(iter->get_string().value);
  }
  iter = doc.find(kKeySiteId);
  if (iter != doc.end()) {
    device.set_site_id(iter->get_string().value);
  }
  iter = doc.find(kKeySiteName);
  if (iter != doc.end()) {
    device.set_site_name(iter->get_string().value);
  }
  iter = doc.find(kKeyUpdatedAt);
  if (iter != doc.end()) {
    device.set_updated_at(iter->get_string().value);
  }
}

// ek_pub 非空时的录入契约校验：sha256(DER) == ek_pub_sha 且为
// P-256 未压缩 SPKI（哈希对象是 base64 解码后的 DER 字节，见迁移计划 §3.2）
// 两个字符串参数语义固定（前公钥后哈希），调用点均传具名变量
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
bool VerifyEkPub(const std::string &ek_pub, const std::string &ek_pub_sha,
                 std::string *message) {
  const auto der = Base64Decode(ek_pub);
  if (!der.has_value() || Sha256Hex(*der) != ek_pub_sha) {
    *message = "ek_pub_sha 核对不一致";
    return false;
  }
  if (!IsSupportedEkPub(*der)) {
    *message = "ek_pub 编码不受支持，请使用 ekauth_cli identity 生成";
    return false;
  }
  return true;
}

}  // namespace

DeviceDao::DeviceDao(mongocxx::pool &pool) : pool_(pool) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClDeviceInfo];
    // device_name 唯一：Create/Update 均有判重，索引作并发兜底
    collection.create_index(make_document(kvp(kKeyDeviceName, 1)),
                            mongocxx::options::index{}.unique(true));
    // ek_pub_sha 是服务器设备认证的反查键，必须唯一；
    // sparse：机械臂无该字段，不受唯一约束
    collection.create_index(
        make_document(kvp(kKeyEkPubSha, 1)),
        mongocxx::options::index{}.unique(true).sparse(true));
    // necessi_fanuc_id 是机械臂认证的反查键，与 ek_pub_sha 同样唯一 +
    // sparse（服务器无该字段）
    collection.create_index(
        make_document(kvp(kKeyFanucId, 1)),
        mongocxx::options::index{}.unique(true).sparse(true));
  } catch (const std::exception &e) {
    LOG(ERROR) << "Create index failed: " << e.what();
  }
}

bool DeviceDao::List(ListDeviceHttpResponse &response,
                     std::optional<std::string_view> site_id) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClDeviceInfo];

    bsoncxx::document::view_or_value filter = {};
    bsoncxx::builder::basic::document site_filter{};
    if (site_id.has_value() && !site_id->empty()) {
      site_filter.append(kvp(kKeySiteId, std::string(*site_id)));
      filter = site_filter.view();
    }

    auto cursor = collection.find(filter);
    for (const auto &doc : cursor) {
      DeviceInfo device;
      ApplyDeviceDocument(doc, device);
      *response.add_devices() = std::move(device);
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "ListDevices failed: " << e.what();
    return false;
  }
}

bool DeviceDao::Create(const CreateDeviceHttpRequest &request,
                       const std::string &site_name,
                       CreateDeviceHttpResponse &response) {
  // 按 device_type 强制字段组合 + ek_pub 核对（见迁移计划 §3.2）
  switch (request.device_type()) {
    case DEVICE_TYPE_SERVER:
      if (request.ek_pub().empty() || request.ek_pub_sha().empty()) {
        response.set_message("服务器设备必须提供 ek_pub 与 ek_pub_sha");
        return false;
      }
      if (!request.necessi_fanuc_id().empty()) {
        response.set_message("服务器设备不能携带 necessi_fanuc_id 字段");
        return false;
      }
      break;
    case DEVICE_TYPE_NECESSI_ARM:
      if (request.necessi_fanuc_id().empty()) {
        response.set_message("机械臂设备必须提供 necessi_fanuc_id");
        return false;
      }
      if (!request.ek_pub().empty() || !request.ek_pub_sha().empty()) {
        response.set_message("机械臂设备不能携带 ek_pub 字段");
        return false;
      }
      break;
    default:
      response.set_message("设备类型无效");
      return false;
  }
  // 机械臂无 ek_pub，跳过核对；服务器分支已保证非空
  if (!request.ek_pub().empty() &&
      !VerifyEkPub(request.ek_pub(), request.ek_pub_sha(),
                   response.mutable_message())) {
    return false;
  }

  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClDeviceInfo];

    const auto existing = collection.find_one(
        make_document(kvp(kKeyDeviceName, request.device_name())));
    if (existing) {
      response.set_message("设备名称已存在");
      return false;
    }

    bsoncxx::builder::basic::document to_insert{};
    to_insert.append(kvp(kKeyDeviceName, request.device_name()));
    to_insert.append(
        kvp(kKeyDeviceType, static_cast<int32_t>(request.device_type())));
    if (!request.ek_pub().empty()) {
      to_insert.append(kvp(kKeyEkPub, request.ek_pub()));
      to_insert.append(kvp(kKeyEkPubSha, request.ek_pub_sha()));
    }
    if (!request.necessi_fanuc_id().empty()) {
      to_insert.append(kvp(kKeyFanucId, request.necessi_fanuc_id()));
    }
    to_insert.append(kvp(kKeySiteId, request.site_id()));
    to_insert.append(kvp(kKeySiteName, site_name));
    to_insert.append(kvp(kKeyUpdatedAt, GetCurrentTimeString()));

    auto result = collection.insert_one(to_insert.view());
    if (!result || result->result().inserted_count() == 0) {
      response.set_message("创建设备失败");
      return false;
    }
    response.set_id(result->inserted_id().get_oid().value.to_string());
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "CreateDevice failed: " << e.what();
    response.set_message("创建设备失败");
    return false;
  }
}

bool DeviceDao::Update(const UpdateDeviceHttpRequest &request,
                       const std::optional<std::string> &site_name,
                       UpdateDeviceHttpResponse &response) {
  // 先取现有文档：类型切换时需要按新类型校验字段组合，
  // 不存在的设备直接报错（与 Delete 语义一致）
  DeviceInfo existing;
  if (!GetById(request.id(), existing)) {
    response.set_message("设备不存在");
    return false;
  }

  const DeviceType current_type = existing.device_type();
  const DeviceType new_type =
      request.has_device_type() ? request.device_type() : current_type;
  if (new_type == DEVICE_TYPE_UNSPECIFIED) {
    response.set_message("设备类型无效");
    return false;
  }

  // 按新类型校验字段组合；类型切换时旧类型的字段在本请求外统一清空
  if (new_type == DEVICE_TYPE_SERVER) {
    const bool ek_pub_provided =
        request.has_ek_pub() && !request.ek_pub().empty();
    if (!ek_pub_provided && current_type != DEVICE_TYPE_SERVER) {
      response.set_message("服务器设备必须提供 ek_pub 与 ek_pub_sha");
      return false;
    }
    if (ek_pub_provided &&
        (!request.has_ek_pub_sha() || request.ek_pub_sha().empty())) {
      response.set_message("修改 ek_pub 时需一并提供 ek_pub_sha 作核对");
      return false;
    }
    if (request.has_necessi_fanuc_id() && !request.necessi_fanuc_id().empty()) {
      response.set_message("服务器设备不能携带 necessi_fanuc_id 字段");
      return false;
    }
  } else {
    const bool fanuc_provided =
        request.has_necessi_fanuc_id() && !request.necessi_fanuc_id().empty();
    if (!fanuc_provided && current_type != DEVICE_TYPE_NECESSI_ARM) {
      response.set_message("机械臂设备必须提供 necessi_fanuc_id");
      return false;
    }
    if ((request.has_ek_pub() && !request.ek_pub().empty()) ||
        (request.has_ek_pub_sha() && !request.ek_pub_sha().empty())) {
      response.set_message("机械臂设备不能携带 ek_pub 字段");
      return false;
    }
  }

  // 修改 ek_pub（非空）时按 ek_pub_sha 核对，与 Create 同规则
  if (request.has_ek_pub() && !request.ek_pub().empty() &&
      !VerifyEkPub(request.ek_pub(), request.ek_pub_sha(),
                   response.mutable_message())) {
    return false;
  }

  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClDeviceInfo];

    // 改名时预查重（排除自身），与唯一索引共同保证 device_name 唯一
    if (request.has_device_name()) {
      const auto dup = collection.find_one(make_document(
          kvp(kKeyDeviceName, request.device_name()),
          kvp(kKeyId, make_document(kvp("$ne", bsoncxx::oid(request.id()))))));
      if (dup) {
        response.set_message("设备名称已存在");
        return false;
      }
    }

    bsoncxx::builder::basic::document update_fields{};
    if (request.has_device_name()) {
      update_fields.append(kvp(kKeyDeviceName, request.device_name()));
    }
    if (request.has_device_type() && new_type != current_type) {
      update_fields.append(kvp(kKeyDeviceType, static_cast<int32_t>(new_type)));
    }
    if (new_type == DEVICE_TYPE_SERVER) {
      if (request.has_ek_pub() && !request.ek_pub().empty()) {
        update_fields.append(kvp(kKeyEkPub, request.ek_pub()));
        update_fields.append(kvp(kKeyEkPubSha, request.ek_pub_sha()));
      }
      if (current_type == DEVICE_TYPE_NECESSI_ARM) {
        // 机械臂 → 服务器：清掉旧类型字段，维持「服务器无 necessi_fanuc_id」
        update_fields.append(kvp(kKeyFanucId, ""));
      }
    } else {
      if (request.has_necessi_fanuc_id() &&
          !request.necessi_fanuc_id().empty()) {
        update_fields.append(kvp(kKeyFanucId, request.necessi_fanuc_id()));
      }
      if (current_type == DEVICE_TYPE_SERVER) {
        // 服务器 → 机械臂：清掉旧类型字段，维持「机械臂无 ek_pub」
        update_fields.append(kvp(kKeyEkPub, ""));
        update_fields.append(kvp(kKeyEkPubSha, ""));
      }
    }
    if (request.has_site_id()) {
      update_fields.append(kvp(kKeySiteId, request.site_id()));
      if (site_name.has_value()) {
        update_fields.append(kvp(kKeySiteName, *site_name));
      }
    }
    if (update_fields.view().empty()) {
      return true;
    }
    update_fields.append(kvp(kKeyUpdatedAt, GetCurrentTimeString()));

    const auto filter = make_document(kvp(kKeyId, bsoncxx::oid(request.id())));
    const auto update = make_document(kvp("$set", update_fields.extract()));
    const auto result = collection.update_one(filter.view(), update.view());
    if (!result || result->matched_count() == 0) {
      response.set_message("设备不存在");
      return false;
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "UpdateDevice failed: " << e.what();
    response.set_message("更新设备失败");
    return false;
  }
}

bool DeviceDao::GetByEkPubSha(const std::string &ek_pub_sha,
                              std::string &ek_pub) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClDeviceInfo];
    const auto doc =
        collection.find_one(make_document(kvp(kKeyEkPubSha, ek_pub_sha)));
    if (!doc) {
      return false;
    }
    auto iter = doc->view().find(kKeyEkPub);
    if (iter == doc->view().end()) {
      // 服务器设备录入契约保证 ek_pub 非空，缺失为脏数据，按未录入兜底
      LOG(ERROR) << "GetByEkPubSha: device doc missing ek_pub field";
      return false;
    }
    ek_pub = iter->get_string().value;
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "GetByEkPubSha failed: " << e.what();
    return false;
  }
}

bool DeviceDao::ExistsByControllerId(const std::string &controller_id) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClDeviceInfo];
    const auto doc =
        collection.find_one(make_document(kvp(kKeyFanucId, controller_id)));
    return doc.has_value();
  } catch (const std::exception &e) {
    LOG(ERROR) << "ExistsByControllerId failed: " << e.what();
    return false;
  }
}

bool DeviceDao::Delete(const DeleteDeviceHttpRequest &request,
                       DeleteDeviceHttpResponse &response) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClDeviceInfo];
    const auto result = collection.delete_one(
        make_document(kvp(kKeyId, bsoncxx::oid(request.id()))));
    if (!result || result->deleted_count() == 0) {
      response.set_message("设备不存在");
      return false;
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "DeleteDevice failed: " << e.what();
    response.set_message("删除设备失败");
    return false;
  }
}

bool DeviceDao::GetById(const std::string &device_id, DeviceInfo &device) {
  try {
    auto client = pool_.acquire();
    auto collection = (*client)[kDbNecessi][kClDeviceInfo];
    const auto doc = collection.find_one(
        make_document(kvp(kKeyId, bsoncxx::oid(device_id))));
    if (!doc) {
      return false;
    }
    ApplyDeviceDocument(doc->view(), device);
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "GetDeviceById failed: " << e.what();
    return false;
  }
}

}  // namespace greenseer
