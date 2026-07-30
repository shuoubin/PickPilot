#pragma once
#include <optional>
#include <string>
#include <string_view>

#include "container.pb.h"
#include "grab_data_detail.pb.h"
#include "mongocxx/pool.hpp"
#include "mongocxx/uri.hpp"
#include "server.pb.h"
#include "site.pb.h"
#include "user.pb.h"
#include "workstation.pb.h"

namespace greenseer {

class MongodbHelper {
 public:
  explicit MongodbHelper(const std::string &uri);
  virtual ~MongodbHelper() = default;

  bool ListServers(GetServerResponse &response,
                   std::optional<std::string_view> site_id = std::nullopt);
  bool CreateServer(const CreateServerRequest &request,
                    CreateServerResponse &response);
  bool DeleteServer(const DeleteServerRequest &request,
                    DeleteServerResponse &response);

  bool GetServer(const std::string &server_id, ServerInfo &out);
  bool FindServerByIp(const std::string &server_ip, ServerInfo &out);
  bool UpdateServerDiskThreshold(const std::string &server_id,
                                 double threshold_percent);
  bool UpdateServerVipConfig(
      const std::string &server_id,
      const google::protobuf::RepeatedPtrField<VipConfig> &vip_configs);
  bool FindMasterServerForVipInSite(std::string_view site_id,
                                    const std::string &virtual_ip,
                                    const std::string &exclude_server_id,
                                    ServerInfo &out);

  bool ListSites(GetSiteResponse &response,
                 std::optional<std::string_view> site_id = std::nullopt);

  bool GetWorkstation(const std::string &workstation_id, WorkstationInfo &info);
  bool ListWorkstations(GetWorkstationResponse &response,
                        std::optional<std::string_view> site_id = std::nullopt);

  bool InsertWorkstation(const CreateWorkstationRequest &request,
                         const std::string &workstation_id);
  bool DeleteWorkstation(const DeleteWorkstationRequest &request);
  bool UpsertWorkstationContainer(
      const std::string &workstation_id,
      const WorkstationContainerInfo &container_info);

  bool InsertUpdateVersion(const std::string &workstation_id,
                           const std::string &version,
                           const std::string &container_name,
                           const std::string &image,
                           const std::string &previous_version);
  bool ListUpdateVersions(const QueryUpdateVersionRequest &request,
                          QueryUpdateVersionResponse &response);

  bool GetProductionHourlyReports(const QueryProductionReportsRequest &request,
                                  ProductionReportsResponse &response);
  bool GetProductionPeakReports(const QueryProductionPeakRequest &request,
                                ProductionPeakResponse &response);

  bool CountUsers(int64_t &count);
  bool CreateUser(const CreateUserRequest &request,
                  const std::string &password_hash,
                  CreateUserResponse &response);
  bool GetUserByUsername(const std::string &username, UserInfo &user,
                         std::string &password_hash);
  bool GetUserById(const std::string &user_id, UserInfo &user);
  bool ListUsers(ListUsersResponse &response);
  bool UpdateUser(const UpdateUserRequest &request,
                  const std::optional<std::string> &password_hash);
  bool DeleteUser(const std::string &user_id);
  bool GetSiteName(const std::string &site_id, std::string &site_name);

 private:
  mongocxx::pool pool_;
};
}  // namespace greenseer
