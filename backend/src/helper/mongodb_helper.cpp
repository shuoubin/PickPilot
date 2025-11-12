#include "mongodb_helper.hpp"

#include "absl/log/log.h"

using bsoncxx::builder::basic::array;
using bsoncxx::builder::basic::kvp;
using bsoncxx::builder::basic::make_document;

namespace greenseer {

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
    auto db_greenseer = (*client)[kDbGreenseer];
    auto cl_server_info = db_greenseer[kClServerInfo];

    auto cursor = cl_server_info.find({});
    for (const auto &doc : cursor) {
      auto *server = response.add_servers();
      server->set_id(doc[kKeyId].get_oid().value.to_string());
      server->set_name(doc[kKeyName].get_string());
      server->set_ip(doc[kKeyIp].get_string());
      server->set_port(doc[kKeyPort].get_int32());
      auto it_dscp = doc.find(kKeyDescription);
      if (it_dscp != doc.end()) {
        server->set_description(it_dscp->get_string());
      }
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
    auto db_greenseer = (*client)[kDbGreenseer];
    auto cl_server_info = db_greenseer[kClServerInfo];

    auto to_insert =
        make_document(kvp(kKeyName, request.name()), kvp(kKeyIp, request.ip()),
                      kvp(kKeyPort, request.port()));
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
    auto db_greenseer = (*client)[kDbGreenseer];
    auto cl_server_info = db_greenseer[kClServerInfo];
    const auto &to_delete_id = request.id();

    auto deleted_doc = cl_server_info.find_one_and_delete(
        make_document(kvp(kKeyId, bsoncxx::oid(to_delete_id))).view());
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

// 查询工作站列表
bool MongodbHelper::ListWorkstations(GetWorkstationResponse &response) {
  try {
    auto client = pool_.acquire();
    auto db_greenseer = (*client)[kDbGreenseer];
    auto cl_workstation_info = db_greenseer[kClWorkstationInfo];

    auto cursor = cl_workstation_info.find({});
    for (const auto &doc : cursor) {
      auto *workstation = response.add_workstations();
      workstation->set_id(doc[kKeyId].get_oid().value.to_string());
      workstation->set_name(doc[kKeyName].get_string());
      auto it_dscp = doc.find(kKeyDescription);
      if (it_dscp != doc.end()) {
        workstation->set_description(it_dscp->get_string());
      }
      workstation->set_serverid(doc[kWorkstationServerId].get_string());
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
    auto db_greenseer = (*client)[kDbGreenseer];
    auto cl_workstation_info = db_greenseer[kClWorkstationInfo];

    auto to_insert =
        make_document(kvp(kKeyName, request.name()),
                      kvp(kKeyDescription, request.description()),
                      kvp(kWorkstationServerId, request.serverid()));

    auto result = cl_workstation_info.insert_one(to_insert.view());
    if (!result || result->result().inserted_count() == 0) {
      response.set_message("插入新工作站失败");
      LOG(ERROR) << "插入新工作站失败:" << request.DebugString();
      return false;
    }
    response.set_id(result->inserted_id().get_oid().value.to_string());
    // Todo init workstation parameter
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
    auto db_greenseer = (*client)[kDbGreenseer];
    auto cl_workstation_info = db_greenseer[kClWorkstationInfo];
    const auto &workstation_id = request.id();
    auto to_delete = make_document(kvp(kKeyId, bsoncxx::oid(workstation_id)));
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

// 查询容器列表
bool MongodbHelper::ListContainers(GetContainerResponse &response) {
  try {
    auto client = pool_.acquire();
    auto db_greenseer = (*client)[kDbGreenseer];
    auto cl_container_info = db_greenseer[kClContainerInfo];

    auto cursor = cl_container_info.find({});
    for (const auto &doc : cursor) {
      auto *container = response.add_containers();
      const std::string container_id{doc[kKeyContainerId].get_string()};
      container->set__id(doc[kKeyId].get_oid().value.to_string());
      container->set_id(container_id);
      container->set_name(doc[kKeyContainerName].get_string());
      container->set_image(doc[kKeyContainerImage].get_string());
      container->set_workstationid(
          doc[kKeyContainerWorkstationId].get_string());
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
    auto db_greenseer = (*client)[kDbGreenseer];
    auto cl_container_info = db_greenseer[kClContainerInfo];

    auto to_insert = make_document(
        kvp(kKeyContainerId, container_id),
        kvp(kKeyContainerName, request.name()),
        kvp(kKeyContainerImage, request.image()),
        kvp(kKeyContainerCmd, ConvertToBson(request.cmd())),
        kvp(kKeyContainerEnv, ConvertToBson(request.env())),
        kvp(kKeyContainerVolumes, ConvertToBson(request.volumes())),
        kvp(kKeyContainerCpus, ConvertToBson(request.cpus())),
        kvp(kKeyContainerMemory, request.memory()),
        kvp(kKeyContainerWorkstationId, request.workstationid()));
    auto result = cl_container_info.insert_one(to_insert.view());
    if (!result || result->result().inserted_count() == 0) {
      response.set_message("插入新容器失败");
      LOG(ERROR) << "插入新容器失败:" << request.DebugString();
      return false;
    }
    response.set_id(result->inserted_id().get_oid().value.to_string());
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
    auto db_greenseer = (*client)[kDbGreenseer];
    auto cl_container_info = db_greenseer[kClContainerInfo];
    const auto &container_id = request.id();
    auto to_delete = make_document(kvp(kKeyContainerId, container_id));
    auto deleted_doc = cl_container_info.find_one_and_delete(to_delete.view());
    if (!deleted_doc) {
      response.set_message("容器不存在");
      LOG(ERROR) << "容器不存在:" << request.DebugString();
      return false;
    }
    // Todo delete workstation parameter
    return true;
  } catch (const std::exception &e) {
    LOG(ERROR) << e.what();
    return false;
  }
}
}  // namespace greenseer