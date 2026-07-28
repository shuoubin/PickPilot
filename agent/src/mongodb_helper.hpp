#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "../../common/parameter.hpp"
#include "agent.pb.h"
#include "container.pb.h"
#include "mongocxx/pool.hpp"
#include "mongocxx/uri.hpp"
#include "workstation.pb.h"

namespace greenseer {

class MongodbHelper {
 public:
  explicit MongodbHelper(const std::string &uri) : pool_(mongocxx::uri(uri)) {}
  virtual ~MongodbHelper() = default;

  bool GetWorkstation(const std::string &workstation_id, WorkstationInfo &info);
  bool CreateWorkstation(const CreateWorkstationRequest &request,
                         CreateWorkstationResponse &response);
  bool DeleteWorkstation(const DeleteWorkstationRequest &request,
                         DeleteWorkstationResponse &response);

  int64_t CountContainersByWorkstationId(const std::string &workstation_id);

  bool ListContainer(std::string_view vip,
                     ContainerStateReportRequest &response);
  bool CreateContainer(const CreateContainerRequest &request,
                       CreateContainerResponse &response);
  bool DeleteContainer(const DeleteContainerRequest &request,
                       DeleteContainerResponse &response);
  bool UpsertWorkstationContainer(
      const std::string &workstation_id,
      const WorkstationContainerInfo &container_info);

  bool DeleteWorkstationParameter(const std::string &workstation_id);
  bool UpsertWorkstationParameter(const std::string &workstation_id,
                                  const std::vector<Parameter> &parameters);

 private:
  mongocxx::pool pool_;
};

}  // namespace greenseer