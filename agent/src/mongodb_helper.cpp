#include "mongodb_helper.hpp"

#include "../../common/timestamp.hpp"
#include "absl/log/log.h"
#include "mongocxx/model/update_one.hpp"

using bsoncxx::builder::basic::array;
using bsoncxx::builder::basic::document;
using bsoncxx::builder::basic::kvp;
using bsoncxx::builder::basic::make_document;

namespace greenseer {

constexpr std::string_view kDbNecessi = "necessi";

constexpr std::string_view kClWorkstationInfo = "workstation_info";
constexpr std::string_view kClWorkstationParameter = "params_manager";

constexpr std::string_view kKeyWorkstationId = "workstation_id";
constexpr std::string_view kKeyId = "_id";

constexpr std::string_view kKeyWorkstationName = "name";
constexpr std::string_view kKeyWorkstationNameAlt = "workstation_name";
constexpr std::string_view kKeyWorkstationVip = "vip";
constexpr std::string_view kKeyWorkstationSiteId = "site_id";
constexpr std::string_view kKeyWorkstationSiteName = "site_name";
constexpr std::string_view kKeyWorkstationEnvs = "envs";
constexpr std::string_view kKeyWorkstationDescription = "description";
constexpr std::string_view kKeyWorkstationContainer = "container";
constexpr std::string_view kKeyWorkstationProductionCode = "production_code";
constexpr std::string_view kKeyWorkstationNumber = "workstation_number";

constexpr std::string_view kKeyContainerName = "name";
constexpr std::string_view kKeyContainerImage = "image";

constexpr std::string_view kKeyParamMgrNodeName = "node_name";
constexpr std::string_view kKeyParamMgrParamKey = "param_key";
constexpr std::string_view kKeyParamMgrParamType = "param_type";
constexpr std::string_view kKeyParamMgrParamValue = "param_value";
constexpr std::string_view kKeyParamMgrCanModify = "can_modify";
constexpr std::string_view kKeyParamMgrLastUpdate = "last_update";
constexpr std::string_view kKeyParamMgrDescription = "description";

namespace {

inline void ApplyContainerSubdocument(
    const bsoncxx::document::view &container_view,
    WorkstationContainerInfo *container) {
  auto iter = container_view.find(kKeyContainerName);
  if (iter != container_view.end()) {
    container->set_name(iter->get_string().value);
  }
  iter = container_view.find(kKeyContainerImage);
  if (iter != container_view.end()) {
    container->set_image(iter->get_string().value);
  }
}

inline void ParseWorkstationDocument(const bsoncxx::document::view &doc_view,
                                     const std::string &workstation_id,
                                     WorkstationInfo &info) {
  info.set_id(workstation_id);
  auto iter = doc_view.find(kKeyWorkstationName);
  if (iter != doc_view.end()) {
    info.set_name(iter->get_string().value);
  } else {
    iter = doc_view.find(kKeyWorkstationNameAlt);
    if (iter != doc_view.end()) {
      info.set_name(iter->get_string().value);
    }
  }
  iter = doc_view.find(kKeyWorkstationSiteId);
  if (iter != doc_view.end()) {
    info.set_site_id(iter->get_string().value);
  }
  iter = doc_view.find(kKeyWorkstationSiteName);
  if (iter != doc_view.end()) {
    info.set_site_name(iter->get_string().value);
  }
  info.set_vip(doc_view[kKeyWorkstationVip].get_string().value);

  iter = doc_view.find(kKeyWorkstationEnvs);
  if (iter != doc_view.end() && iter->type() == bsoncxx::type::k_array) {
    for (const auto &env : iter->get_array().value) {
      info.add_envs(env.get_string().value);
    }
  }
  iter = doc_view.find(kKeyWorkstationDescription);
  if (iter != doc_view.end()) {
    info.set_description(iter->get_string().value);
  }
  iter = doc_view.find(kKeyWorkstationContainer);
  if (iter != doc_view.end() && iter->type() == bsoncxx::type::k_document) {
    ApplyContainerSubdocument(iter->get_document().view(),
                              info.mutable_container());
  }
}

}  // namespace

bool MongodbHelper::GetWorkstation(const std::string &workstation_id,
                                   WorkstationInfo &info) {
  try {
    auto client = pool_.acquire();
    auto db_necessi = (*client)[kDbNecessi];
    auto cl_workstation_info = db_necessi[kClWorkstationInfo];
    const auto doc = cl_workstation_info.find_one(
        make_document(kvp(kKeyId, bsoncxx::oid(workstation_id))).view());
    if (!doc) {
      return false;
    }
    ParseWorkstationDocument(doc->view(), workstation_id, info);
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "GetWorkstation failed: " << e.what();
    return false;
  }
}

bool MongodbHelper::ListContainer(std::string_view vip,
                                  ContainerStateReportRequest &response) {
  try {
    auto client = pool_.acquire();
    auto db_necessi = (*client)[kDbNecessi];
    auto cl_workstation_info = db_necessi[kClWorkstationInfo];

    auto cursor =
        cl_workstation_info.find(make_document(kvp(kKeyWorkstationVip, vip)));
    for (const auto &doc : cursor) {
      auto iter = doc.find(kKeyWorkstationContainer);
      if (iter != doc.end() && iter->type() == bsoncxx::type::k_document) {
        ApplyContainerSubdocument(iter->get_document().view(),
                                  response.add_containers());
      }
    }
    return true;
  } catch (const std::exception &e) {
    response.clear_containers();
    LOG(ERROR) << "ListContainer failed: " << e.what();
    return false;
  }
}

bool MongodbHelper::CreateWorkstation(const CreateWorkstationRequest &request,
                                      CreateWorkstationResponse &response) {
  try {
    auto client = pool_.acquire();
    auto db_necessi = (*client)[kDbNecessi];
    auto cl_workstation_info = db_necessi[kClWorkstationInfo];

    auto envs_builder = array{};
    for (const auto &env : request.envs()) {
      envs_builder.append(env);
    }

    const bsoncxx::oid oid;
    const std::string workstation_id = oid.to_string();

    document to_insert{};
    to_insert.append(kvp(kKeyId, oid));
    to_insert.append(kvp(kKeyWorkstationId, workstation_id));
    to_insert.append(kvp(kKeyWorkstationName, request.name()));
    to_insert.append(kvp(kKeyWorkstationNameAlt, request.name()));
    to_insert.append(kvp(kKeyWorkstationVip, request.vip()));
    to_insert.append(kvp(kKeyWorkstationSiteId, request.site_id()));
    if (!request.site_name().empty()) {
      to_insert.append(kvp(kKeyWorkstationSiteName, request.site_name()));
    }
    to_insert.append(kvp(kKeyWorkstationEnvs, envs_builder.view()));
    if (!request.production_code().empty()) {
      to_insert.append(
          kvp(kKeyWorkstationProductionCode, request.production_code()));
    }
    if (request.workstation_number() != 0) {
      to_insert.append(
          kvp(kKeyWorkstationNumber, request.workstation_number()));
    }
    if (request.has_description()) {
      to_insert.append(kvp(kKeyWorkstationDescription, request.description()));
    }
    auto result = cl_workstation_info.insert_one(to_insert.view());
    if (!result || result->result().inserted_count() == 0) {
      response.set_message("插入新工位失败");
      LOG(ERROR) << "Insert workstation failed: " << request.DebugString();
      return false;
    }
    response.set_id(workstation_id);
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "CreateWorkstation failed: " << e.what();
    return false;
  }
}

bool MongodbHelper::DeleteWorkstation(const DeleteWorkstationRequest &request,
                                      DeleteWorkstationResponse &response) {
  try {
    auto client = pool_.acquire();
    auto db_necessi = (*client)[kDbNecessi];
    auto cl_workstation_info = db_necessi[kClWorkstationInfo];
    const auto &workstation_id = request.id();
    auto to_delete = make_document(kvp(kKeyId, bsoncxx::oid(workstation_id)));
    auto deleted_doc =
        cl_workstation_info.find_one_and_delete(to_delete.view());
    if (!deleted_doc) {
      response.set_message("工位不存在");
      return false;
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "DeleteWorkstation failed: " << e.what();
    return false;
  }
}

int64_t MongodbHelper::CountContainersByWorkstationId(
    const std::string &workstation_id) {
  try {
    auto client = pool_.acquire();
    auto db_necessi = (*client)[kDbNecessi];
    auto cl_workstation_info = db_necessi[kClWorkstationInfo];
    auto filter = make_document(
        kvp(kKeyId, bsoncxx::oid(workstation_id)),
        kvp(kKeyWorkstationContainer, make_document(kvp("$exists", true))));
    return cl_workstation_info.count_documents(filter.view());
  } catch (const std::exception &e) {
    LOG(ERROR) << "CountContainersByWorkstationId failed: " << e.what();
    return -1;
  }
}

bool MongodbHelper::CreateContainer(const CreateContainerRequest &request,
                                    CreateContainerResponse &response) {
  WorkstationContainerInfo container_info;
  container_info.set_name(request.name());
  container_info.set_image(request.image());
  container_info.set_status(CONTAINER_STATE_CREATED);
  if (!UpsertWorkstationContainer(request.workstation_id(), container_info)) {
    response.set_message("写入工位容器信息失败");
    return false;
  }
  return true;
}

bool MongodbHelper::DeleteContainer(const DeleteContainerRequest &request,
                                    DeleteContainerResponse &response) {
  try {
    auto client = pool_.acquire();
    auto db_necessi = (*client)[kDbNecessi];
    auto cl_workstation_info = db_necessi[kClWorkstationInfo];
    const auto filter =
        make_document(kvp(kKeyId, bsoncxx::oid(request.workstation_id())));
    auto doc = cl_workstation_info.find_one(filter.view());
    if (!doc) {
      response.set_message("容器不存在");
      LOG(ERROR) << "Container not found: " << request.DebugString();
      return false;
    }
    auto view = doc->view();
    auto it_container = view.find(kKeyWorkstationContainer);
    if (it_container == view.end() ||
        it_container->type() != bsoncxx::type::k_document) {
      response.set_message("容器不存在");
      return false;
    }
    auto container_view = it_container->get_document().view();
    std::string container_name;
    auto it_name = container_view.find(kKeyContainerName);
    if (it_name != container_view.end()) {
      container_name = std::string(it_name->get_string().value);
    }
    if (request.id() != container_name) {
      response.set_message("容器不存在");
      return false;
    }
    auto unset_update = make_document(
        kvp("$unset", make_document(kvp(kKeyWorkstationContainer, ""))));
    cl_workstation_info.update_one(filter.view(), unset_update.view());
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "DeleteContainer failed: " << e.what();
    return false;
  }
}

bool MongodbHelper::UpsertWorkstationContainer(
    const std::string &workstation_id,
    const WorkstationContainerInfo &container_info) {
  try {
    auto client = pool_.acquire();
    auto db_necessi = (*client)[kDbNecessi];
    auto cl_workstation_info = db_necessi[kClWorkstationInfo];
    auto filter = make_document(kvp(kKeyId, bsoncxx::oid(workstation_id)));
    auto update = make_document(kvp(
        "$set",
        make_document(kvp(
            kKeyWorkstationContainer,
            make_document(kvp(kKeyContainerName, container_info.name()),
                          kvp(kKeyContainerImage, container_info.image()))))));
    auto result = cl_workstation_info.update_one(filter.view(), update.view());
    return result && result->matched_count() > 0;
  } catch (const std::exception &e) {
    LOG(ERROR) << "UpsertWorkstationContainer failed: " << e.what();
    return false;
  }
}

bool MongodbHelper::DeleteWorkstationParameter(
    const std::string &workstation_id) {
  try {
    auto client = pool_.acquire();
    auto db_necessi = (*client)[kDbNecessi];
    auto cl_workstation_parameter = db_necessi[kClWorkstationParameter];

    cl_workstation_parameter.delete_many(
        make_document(kvp(kKeyWorkstationId, workstation_id)).view());
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "DeleteWorkstationParameter failed: " << e.what();
    return false;
  }
}

bool MongodbHelper::UpsertWorkstationParameter(
    const std::string &workstation_id,
    const std::vector<Parameter> &parameters) {
  try {
    auto client = pool_.acquire();
    auto db_necessi = (*client)[kDbNecessi];
    auto cl_workstation_parameter = db_necessi[kClWorkstationParameter];

    const std::string last_update_str = GetCurrentTimeString();

    std::vector<mongocxx::model::write> writes;
    for (const auto &param : parameters) {
      document filter{};
      filter.append(kvp(kKeyWorkstationId, workstation_id));
      filter.append(kvp(kKeyParamMgrNodeName, param.node_name));
      filter.append(kvp(kKeyParamMgrParamKey, param.param_key));

      document update_doc{};
      update_doc.append(kvp(kKeyWorkstationId, workstation_id));
      update_doc.append(kvp(kKeyParamMgrNodeName, param.node_name));
      update_doc.append(kvp(kKeyParamMgrParamKey, param.param_key));
      update_doc.append(
          kvp(kKeyParamMgrParamType, static_cast<int>(param.param_type)));
      update_doc.append(kvp(kKeyParamMgrParamValue, param.param_value));
      update_doc.append(kvp(kKeyParamMgrCanModify, param.can_modify));
      update_doc.append(kvp(kKeyParamMgrLastUpdate, last_update_str));
      update_doc.append(kvp(kKeyParamMgrDescription, param.description));

      document update{};
      update.append(kvp("$set", update_doc.extract()));

      mongocxx::model::update_one update_op(filter.extract(), update.extract());
      update_op.upsert(true);
      writes.emplace_back(std::move(update_op));
    }

    if (!writes.empty()) {
      const mongocxx::options::bulk_write bulk_opts;
      cl_workstation_parameter.bulk_write(writes, bulk_opts);
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "UpsertWorkstationParameter failed: " << e.what();
    return false;
  }
}

}  // namespace greenseer