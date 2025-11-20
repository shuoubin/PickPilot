#pragma once
#include <string_view>

#include "container.pb.h"
#include "mongocxx/pool.hpp"
#include "mongocxx/uri.hpp"
#include "server.pb.h"
#include "util/parameter.hpp"
#include "workstation.pb.h"

namespace greenseer {

const std::string kDbGreenseer = "greenseer";
const std::string kDbNecessi = "necessi";
const std::string kClServerInfo = "server_info";
const std::string kClWorkstationInfo = "workstation_info";
const std::string kClContainerInfo = "container_info";
const std::string kClWorkstationParameter = "param_manager";

const std::string kKeyWorkstationId = "workstation_id";

const std::string kKeyId = "_id";
const std::string kKeyName = "name";
const std::string kKeyIp = "ip";
const std::string kKeyPort = "port";
const std::string kKeyDescription = "description";

const std::string kWorkstationServerId = "server_id";

const std::string kKeyContainerId = "id";
const std::string kKeyContainerName = "name";
const std::string kKeyContainerImage = "image";
const std::string kKeyContainerCmd = "cmd";
const std::string kKeyContainerEnv = "env";
const std::string kKeyContainerVolumes = "volumes";
const std::string kKeyContainerCpus = "cpus";
const std::string kKeyContainerMemory = "memory";

const std::string kConfigMutableFile =
    "configs/workstation-parameter-mutable.json";
const std::string kConfigImmutableFile =
    "configs/workstation-parameter-immutable.json";

class MongodbHelper {
 public:
  MongodbHelper(const std::string &uri) : pool_(mongocxx::uri(uri)){};
  virtual ~MongodbHelper() = default;

  bool ListServers(GetServerResponse &response);
  bool CreateServer(const CreateServerRequest &request,
                    CreateServerResponse &response);
  bool DeleteServer(const DeleteServerRequest &request,
                    DeleteServerResponse &response);

  bool ListWorkstations(GetWorkstationResponse &response);
  bool CreateWorkstation(const CreateWorkstationRequest &request,
                         CreateWorkstationResponse &response);
  bool DeleteWorkstation(const DeleteWorkstationRequest &request,
                         DeleteWorkstationResponse &response);

  bool ListContainers(GetContainerResponse &response);
  bool CreateContainer(const CreateContainerRequest &request,
                       CreateContainerResponse &response,
                       const std::string &container_id);
  bool DeleteContainer(const DeleteContainerRequest &request,
                       DeleteContainerResponse &response);

  bool DeleteWorkstationParameter(const std::string &workstation_id);
  bool UpsertWorkstationParameter(const std::string &workstation_id,
                                  const std::vector<Parameter> &parameters);

 private:
  mongocxx::pool pool_;
};
}  // namespace greenseer