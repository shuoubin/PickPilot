#pragma once

// 跨集合共享的库名/集合名/键名。
// 各集合特有的键名定义在对应 DAO 的 .cpp 中。
namespace greenseer {

constexpr std::string_view kDbNecessi = "necessi";
constexpr std::string_view kClUserInfo = "user_info";
constexpr std::string_view kClSiteInfo = "site_info";
constexpr std::string_view kClServerInfo = "server_info";
constexpr std::string_view kClWorkstationInfo = "workstation_info";
constexpr std::string_view kClDeviceInfo = "device_info";
constexpr std::string_view kClUpdateVersion = "update_version";
constexpr std::string_view kClAgentUpdateVersion = "agent_update_version";
constexpr std::string_view kClBatchJob = "batch_job";

constexpr std::string_view kKeyId = "_id";
// 多个集合（user/server/workstation）都冗余存储 site_id/site_name，键名统一
constexpr std::string_view kKeySiteId = "site_id";
constexpr std::string_view kKeySiteName = "site_name";

}  // namespace greenseer
