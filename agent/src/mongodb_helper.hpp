#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "../../common/parameter.hpp"
#include "agent.pb.h"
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

  bool ListWorkstationNamesByVip(std::string_view vip,
                                 std::vector<std::string> &workstation_names);

  bool DeleteWorkstationParameter(const std::string &workstation_id);
  bool UpsertWorkstationParameter(const std::string &workstation_id,
                                  const std::vector<Parameter> &parameters);

 private:
  mongocxx::pool pool_;
};

}  // namespace greenseer