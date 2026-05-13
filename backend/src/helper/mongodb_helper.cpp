#include "mongodb_helper.hpp"

#include <chrono>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <sstream>

#include "absl/log/log.h"
#include "mongocxx/model/update_one.hpp"
#include "util/timestamp.hpp"

using bsoncxx::builder::basic::array;
using bsoncxx::builder::basic::document;
using bsoncxx::builder::basic::kvp;
using bsoncxx::builder::basic::make_document;

namespace greenseer {

const std::string k_db_greenseer = "greenseer";
const std::string k_db_necessi = "necessi";
const std::string k_cl_server_info = "server_info";
const std::string k_cl_workstation_info = "workstation_info";
const std::string k_cl_container_info = "container_info";
const std::string k_cl_workstation_parameter = "params_manager";

const std::string k_key_workstation_id = "workstation_id";

const std::string k_key_id = "_id";
const std::string k_key_name = "name";
const std::string k_key_ip = "ip";
const std::string k_key_port = "port";
const std::string k_key_description = "description";
const std::string k_key_disk_threshold_percent = "disk_threshold_percent";

constexpr double k_default_disk_threshold_percent = 0.8;

const std::string k_key_server_id = "server_id";
const std::string k_key_envs = "envs";
const std::string k_key_app_link = "app_link";

const std::string k_key_container_id = "id";
const std::string k_key_container_name = "name";
const std::string k_key_container_image = "image";
const std::string k_key_container_cmd = "cmd";
const std::string k_key_container_env = "env";
const std::string k_key_container_volumes = "volumes";
const std::string k_key_container_cpus = "cpus";
const std::string k_key_container_memory = "memory";

const std::string k_key_node_name = "node_name";
const std::string k_key_param_key = "param_key";
const std::string k_key_param_type = "param_type";
const std::string k_key_param_value = "param_value";
const std::string k_key_can_modify = "can_modify";
const std::string k_key_last_update = "last_update";

// 将protobuf的repeated string转换为bson的array
bsoncxx::builder::basic::array ConvertToBson(
    const google::protobuf::RepeatedPtrField<::std::string> &message) {
  auto array_builder = array{};
  for (const auto &ele : message) {
    array_builder.append(ele);
  }
  return array_builder;
}

// 查询服务器列表
bool MongodbHelper::ListServers(GetServerResponse &response) {
  try {
    auto client = pool_.acquire();
    auto db_greenseer = (*client)[k_db_greenseer];
    auto cl_server_info = db_greenseer[k_cl_server_info];

    auto cursor = cl_server_info.find({});
    for (const auto &doc : cursor) {
      auto *server = response.add_servers();
      server->set_id(doc[k_key_id].get_oid().value.to_string());
      server->set_name(doc[k_key_name].get_string());
      server->set_ip(doc[k_key_ip].get_string());
      server->set_port(doc[k_key_port].get_int32());
      auto it_dscp = doc.find(k_key_description);
      if (it_dscp != doc.end()) {
        server->set_description(it_dscp->get_string());
      }
      double threshold = k_default_disk_threshold_percent;
      auto it_th = doc.find(k_key_disk_threshold_percent);
      if (it_th != doc.end()) {
        if (it_th->type() == bsoncxx::type::k_double) {
          threshold = it_th->get_double();
        } else if (it_th->type() == bsoncxx::type::k_int32) {
          threshold = static_cast<double>(it_th->get_int32().value);
        }
      }
      server->set_disk_threshold_percent(threshold);
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << e.what();
    return false;
  }
}

// 创建服务器
bool MongodbHelper::CreateServer(const CreateServerRequest &request,
                                 CreateServerResponse &response) {
  try {
    auto client = pool_.acquire();
    auto db_greenseer = (*client)[k_db_greenseer];
    auto cl_server_info = db_greenseer[k_cl_server_info];

    auto to_insert = make_document(
        kvp(k_key_name, request.name()), kvp(k_key_ip, request.ip()),
        kvp(k_key_port, request.port()),
        kvp(k_key_disk_threshold_percent, k_default_disk_threshold_percent));
    auto result = cl_server_info.insert_one(to_insert.view());
    if (!result || result->result().inserted_count() == 0) {
      response.set_message("插入新服务器失败");
      LOG(ERROR) << "插入新服务器失败:" << request.DebugString();
      return false;
    }
    response.set_id(result->inserted_id().get_oid().value.to_string());
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << e.what();
    return false;
  }
}

// 删除服务器
bool MongodbHelper::DeleteServer(const DeleteServerRequest &request,
                                 DeleteServerResponse &response) {
  try {
    auto client = pool_.acquire();
    auto db_greenseer = (*client)[k_db_greenseer];
    auto cl_server_info = db_greenseer[k_cl_server_info];
    const auto &to_delete_id = request.id();

    auto deleted_doc = cl_server_info.find_one_and_delete(
        make_document(kvp(k_key_id, bsoncxx::oid(to_delete_id))).view());
    if (!deleted_doc) {
      response.set_message("服务器不存在");
      LOG(ERROR) << "服务器不存在:" << request.DebugString();
      return false;
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << e.what();
    return false;
  }
}

bool MongodbHelper::GetServer(const std::string &server_id, ServerInfo &out) {
  try {
    auto client = pool_.acquire();
    auto db_greenseer = (*client)[k_db_greenseer];
    auto cl_server_info = db_greenseer[k_cl_server_info];
    const auto doc = cl_server_info.find_one(
        make_document(kvp(k_key_id, bsoncxx::oid(server_id))).view());
    if (!doc) {
      return false;
    }
    const auto doc_view = doc->view();
    out.set_id(server_id);
    out.set_name(doc_view[k_key_name].get_string().value);
    out.set_ip(doc_view[k_key_ip].get_string().value);
    out.set_port(doc_view[k_key_port].get_int32());
    auto it_dscp = doc_view.find(k_key_description);
    if (it_dscp != doc_view.end()) {
      out.set_description(it_dscp->get_string().value);
    }
    double threshold = k_default_disk_threshold_percent;
    auto it_th = doc_view.find(k_key_disk_threshold_percent);
    if (it_th != doc_view.end()) {
      if (it_th->type() == bsoncxx::type::k_double) {
        threshold = it_th->get_double();
      } else if (it_th->type() == bsoncxx::type::k_int32) {
        threshold = static_cast<double>(it_th->get_int32().value);
      }
    }
    out.set_disk_threshold_percent(threshold);
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << e.what();
    return false;
  }
}

bool MongodbHelper::UpdateServerDiskThreshold(const std::string &server_id,
                                              double threshold_percent) {
  try {
    auto client = pool_.acquire();
    auto db_greenseer = (*client)[k_db_greenseer];
    auto cl_server_info = db_greenseer[k_cl_server_info];
    auto filter = make_document(kvp(k_key_id, bsoncxx::oid(server_id))).view();
    auto update = make_document(kvp(
        "$set",
        make_document(kvp(k_key_disk_threshold_percent, threshold_percent))));
    auto result = cl_server_info.update_one(filter, update.view());
    return static_cast<bool>(result) && result->matched_count() != 0U;
  } catch (const std::exception &e) {
    LOG(ERROR) << e.what();
    return false;
  }
}

// 获取工作站信息
bool MongodbHelper::GetWorkstation(const std::string &workstation_id,
                                   WorkstationInfo &info) {
  try {
    auto client = pool_.acquire();
    auto db_greenseer = (*client)[k_db_necessi];
    auto cl_workstation_info = db_greenseer[k_cl_workstation_info];
    const auto doc = cl_workstation_info.find_one(
        make_document(kvp(k_key_id, bsoncxx::oid(workstation_id))).view());
    if (!doc) {
      return false;
    }
    const auto doc_view = doc->view();
    info.set_id(workstation_id);
    info.set_name(doc_view[k_key_name].get_string().value);
    info.set_server_id(doc_view[k_key_server_id].get_string().value);
    for (const auto &env : doc_view[k_key_envs].get_array().value) {
      info.add_envs(env.get_string().value);
    }
    auto it_desc = doc_view.find(k_key_description);
    if (it_desc != doc_view.end()) {
      info.set_description(it_desc->get_string().value);
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << e.what();
    return false;
  }
}

// 查询工作站列表
bool MongodbHelper::ListWorkstations(GetWorkstationResponse &response) {
  try {
    auto client = pool_.acquire();
    auto db_greenseer = (*client)[k_db_necessi];
    auto cl_workstation_info = db_greenseer[k_cl_workstation_info];

    auto cursor = cl_workstation_info.find({});
    for (const auto &doc : cursor) {
      auto *workstation = response.add_workstations();
      workstation->set_id(doc[k_key_id].get_oid().value.to_string());
      workstation->set_name(doc[k_key_name].get_string());
      workstation->set_server_id(doc[k_key_server_id].get_string());
      workstation->set_app_link(doc[k_key_app_link].get_string());
      auto it_desc = doc.find(k_key_description);
      if (it_desc != doc.end()) {
        workstation->set_description(it_desc->get_string().value);
      }
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << e.what();
    return false;
  }
}

// 创建工作站
bool MongodbHelper::CreateWorkstation(const CreateWorkstationRequest &request,
                                      CreateWorkstationResponse &response) {
  try {
    auto client = pool_.acquire();
    auto db_greenseer = (*client)[k_db_necessi];
    auto cl_workstation_info = db_greenseer[k_cl_workstation_info];

    auto envs_builder = array{};
    for (const auto &env : request.envs()) {
      envs_builder.append(env);
    }

    document to_insert{};
    to_insert.append(kvp(k_key_name, request.name()));
    to_insert.append(kvp(k_key_server_id, request.server_id()));
    to_insert.append(kvp(k_key_app_link, request.app_link()));
    to_insert.append(kvp(k_key_envs, envs_builder.view()));
    if (request.has_description()) {
      to_insert.append(kvp(k_key_description, request.description()));
    }
    auto result = cl_workstation_info.insert_one(to_insert.view());
    if (!result || result->result().inserted_count() == 0) {
      response.set_message("插入新工作站失败");
      LOG(ERROR) << "插入新工作站失败:" << request.DebugString();
      return false;
    }
    response.set_id(result->inserted_id().get_oid().value.to_string());
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << e.what();
    return false;
  }
}

// 删除工作站
bool MongodbHelper::DeleteWorkstation(const DeleteWorkstationRequest &request,
                                      DeleteWorkstationResponse &response) {
  try {
    auto client = pool_.acquire();
    auto db_greenseer = (*client)[k_db_necessi];
    auto cl_workstation_info = db_greenseer[k_cl_workstation_info];
    const auto &workstation_id = request.id();
    auto to_delete = make_document(kvp(k_key_id, bsoncxx::oid(workstation_id)));
    auto deleted_doc =
        cl_workstation_info.find_one_and_delete(to_delete.view());
    if (!deleted_doc) {
      response.set_message("工作站不存在");
      return false;
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << e.what();
    return false;
  }
}

int64_t MongodbHelper::CountWorkstationsByServerId(
    const std::string &server_id) {
  try {
    auto client = pool_.acquire();
    auto db_greenseer = (*client)[k_db_necessi];
    auto cl_workstation_info = db_greenseer[k_cl_workstation_info];

    return cl_workstation_info.count_documents(
        make_document(kvp(k_key_server_id, server_id)).view());
  } catch (const std::exception &e) {
    LOG(ERROR) << e.what();
    return -1;
  }
}

int64_t MongodbHelper::CountContainersByWorkstationId(
    const std::string &workstation_id) {
  try {
    auto client = pool_.acquire();
    auto db_greenseer = (*client)[k_db_greenseer];
    auto cl_container_info = db_greenseer[k_cl_container_info];

    return cl_container_info.count_documents(
        make_document(kvp(k_key_workstation_id, workstation_id)).view());
  } catch (const std::exception &e) {
    LOG(ERROR) << e.what();
    return -1;
  }
}

// 查询容器列表
bool MongodbHelper::ListContainers(GetContainerResponse &response) {
  try {
    auto client = pool_.acquire();
    auto db_greenseer = (*client)[k_db_greenseer];
    auto cl_container_info = db_greenseer[k_cl_container_info];

    auto cursor = cl_container_info.find({});
    for (const auto &doc : cursor) {
      auto *container = response.add_containers();
      const std::string container_id{doc[k_key_container_id].get_string()};
      container->set__id(doc[k_key_id].get_oid().value.to_string());
      container->set_id(container_id);
      container->set_name(doc[k_key_container_name].get_string());
      container->set_image(doc[k_key_container_image].get_string());
      container->set_workstation_id(doc[k_key_workstation_id].get_string());
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << e.what();
    return false;
  }
}

// 创建容器
bool MongodbHelper::CreateContainer(const CreateContainerRequest &request,
                                    CreateContainerResponse &response,
                                    const std::string &container_id) {
  try {
    auto client = pool_.acquire();
    auto db_greenseer = (*client)[k_db_greenseer];
    auto cl_container_info = db_greenseer[k_cl_container_info];

    auto to_insert = make_document(
        kvp(k_key_container_id, container_id),
        kvp(k_key_container_name, request.name()),
        kvp(k_key_container_image, request.image()),
        kvp(k_key_container_cmd, ConvertToBson(request.cmd())),
        kvp(k_key_container_env, ConvertToBson(request.env())),
        kvp(k_key_container_volumes, ConvertToBson(request.volumes())),
        kvp(k_key_container_cpus, ConvertToBson(request.cpus())),
        kvp(k_key_container_memory, request.memory()),
        kvp(k_key_workstation_id, request.workstation_id()));
    auto result = cl_container_info.insert_one(to_insert.view());
    if (!result || result->result().inserted_count() == 0) {
      response.set_message("插入新容器失败");
      LOG(ERROR) << "插入新容器失败:" << request.DebugString();
      return false;
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << e.what();
    return false;
  }
}

// 删除容器
bool MongodbHelper::DeleteContainer(const DeleteContainerRequest &request,
                                    DeleteContainerResponse &response) {
  try {
    auto client = pool_.acquire();
    auto db_greenseer = (*client)[k_db_greenseer];
    auto cl_container_info = db_greenseer[k_cl_container_info];
    const auto &container_id = request.id();
    auto to_delete = make_document(kvp(k_key_container_id, container_id));
    auto deleted_doc = cl_container_info.find_one_and_delete(to_delete.view());
    if (!deleted_doc) {
      response.set_message("容器不存在");
      LOG(ERROR) << "容器不存在:" << request.DebugString();
      return false;
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << e.what();
    return false;
  }
}

bool MongodbHelper::DeleteWorkstationParameter(
    const std::string &workstation_id) {
  try {
    auto client = pool_.acquire();
    auto db_greenseer = (*client)[k_db_necessi];
    auto cl_workstation_parameter = db_greenseer[k_cl_workstation_parameter];

    auto result = cl_workstation_parameter.delete_many(
        make_document(kvp(k_key_workstation_id, workstation_id)).view());
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << e.what();
    return false;
  }
}

bool MongodbHelper::UpsertWorkstationParameter(
    const std::string &workstation_id,
    const std::vector<Parameter> &parameters) {
  try {
    auto client = pool_.acquire();
    auto db_greenseer = (*client)[k_db_necessi];
    auto cl_workstation_parameter = db_greenseer[k_cl_workstation_parameter];

    // 获取当前时间字符串
    const std::string last_update_str = GetCurrentTimeString();

    // 准备批量写入操作列表
    std::vector<mongocxx::model::write> writes;
    for (const auto &param : parameters) {
      // 构建查询条件：workstation_id、node_name和param_key
      document filter{};
      filter.append(kvp(k_key_workstation_id, workstation_id));
      filter.append(kvp(k_key_node_name, param.node_name));
      filter.append(kvp(k_key_param_key, param.param_key));

      // 构建更新文档，使用$set操作符
      document update_doc{};
      update_doc.append(kvp(k_key_workstation_id, workstation_id));
      update_doc.append(kvp(k_key_node_name, param.node_name));
      update_doc.append(kvp(k_key_param_key, param.param_key));
      update_doc.append(
          kvp(k_key_param_type, static_cast<int>(param.param_type)));
      update_doc.append(kvp(k_key_param_value, param.param_value));
      update_doc.append(kvp(k_key_can_modify, param.can_modify));
      update_doc.append(kvp(k_key_last_update, last_update_str));
      update_doc.append(kvp(k_key_description, param.description));

      document update{};
      update.append(kvp("$set", update_doc.extract()));

      // 创建update_one操作，使用upsert选项
      mongocxx::model::update_one update_op(filter.extract(), update.extract());
      update_op.upsert(true);
      writes.emplace_back(std::move(update_op));
    }

    // 批量执行所有写入操作
    if (!writes.empty()) {
      const mongocxx::options::bulk_write bulk_opts;
      cl_workstation_parameter.bulk_write(writes, bulk_opts);
    }
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "更新工作站参数失败: " << e.what();
    return false;
  }
}

bool MongodbHelper::GetWorkstationParamValue(const std::string &workstation_id,
                                             const std::string &node_name,
                                             const std::string &param_key,
                                             std::string &out_value) {
  try {
    auto client = pool_.acquire();
    auto database = (*client)[k_db_necessi];
    auto coll = database[k_cl_workstation_parameter];

    auto filter = make_document(kvp(k_key_workstation_id, workstation_id),
                                kvp(k_key_node_name, node_name),
                                kvp(k_key_param_key, param_key));
    auto result = coll.find_one(filter.view());
    if (!result) {
      return false;
    }
    auto view = result->view();
    auto value_it = view.find(k_key_param_value);
    if (value_it == view.end()) {
      return false;
    }
    out_value = std::string(value_it->get_string().value);
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << "查询工位参数失败: " << e.what();
    return false;
  }
}

}  // namespace greenseer