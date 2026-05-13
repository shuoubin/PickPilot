#pragma once
#include <string_view>

#include "container.pb.h"
#include "mongocxx/pool.hpp"
#include "mongocxx/uri.hpp"
#include "server.pb.h"
#include "util/parameter.hpp"
#include "workstation.pb.h"

namespace greenseer {

class MongodbHelper {
 public:
  MongodbHelper(const std::string &uri) : pool_(mongocxx::uri(uri)){};
  virtual ~MongodbHelper() = default;

  bool ListServers(GetServerResponse &response);
  bool CreateServer(const CreateServerRequest &request,
                    CreateServerResponse &response);
  bool DeleteServer(const DeleteServerRequest &request,
                    DeleteServerResponse &response);

  bool GetServer(const std::string &server_id, ServerInfo &out);
  bool UpdateServerDiskThreshold(const std::string &server_id,
                                 double threshold_percent);

  bool GetWorkstation(const std::string &workstation_id, WorkstationInfo &info);
  bool ListWorkstations(GetWorkstationResponse &response);
  bool CreateWorkstation(const CreateWorkstationRequest &request,
                         CreateWorkstationResponse &response);
  bool DeleteWorkstation(const DeleteWorkstationRequest &request,
                         DeleteWorkstationResponse &response);

  int64_t CountWorkstationsByServerId(const std::string &server_id);
  int64_t CountContainersByWorkstationId(const std::string &workstation_id);

  bool ListContainers(GetContainerResponse &response);
  bool CreateContainer(const CreateContainerRequest &request,
                       CreateContainerResponse &response,
                       const std::string &container_id);
  bool DeleteContainer(const DeleteContainerRequest &request,
                       DeleteContainerResponse &response);

  bool DeleteWorkstationParameter(const std::string &workstation_id);
  bool UpsertWorkstationParameter(const std::string &workstation_id,
                                  const std::vector<Parameter> &parameters);

  // 按工位查询参数值（用于生产数据查询时获取该工位 necessi watchdog HTTP 端口）
  bool GetWorkstationParamValue(const std::string &workstation_id,
                                const std::string &node_name,
                                const std::string &param_key,
                                std::string &out_value);

 private:
  mongocxx::pool pool_;
};
}  // namespace greenseer