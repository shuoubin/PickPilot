#include <array>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <string_view>

#include "absl/log/log.h"
#include "google/protobuf/empty.pb.h"
#include "google/protobuf/util/json_util.h"
#include "helper/http_client.hpp"
#include "necessi_grab_data_detail.pb.h"
#include "necessi_watchdog_bridge.pb.h"
#include "server.hpp"
#include "util/json.hpp"

namespace greenseer {

namespace {

constexpr std::string_view kConfigMutableFile =
    "configs/workstation-parameter-mutable.json";
constexpr std::string_view kConfigImmutableFile =
    "configs/workstation-parameter-immutable.json";
constexpr std::string_view kWatchdogNode = "watchdog_node";
constexpr std::string_view kNecessiHostPathEnvKey = "NECESSI_HOST_PATH";
constexpr std::string_view kNecessiContainerPathEnvKey =
    "NECESSI_CONTAINER_PATH";
constexpr std::string_view kDefaultHostPath = "/data/necessi";
constexpr std::string_view kDefaultContainerPath = "/workspaces/necessi";
constexpr std::string_view kNecessiImagePrefix = "yincheng/necessi/release";

// Docker API 返回的 Names 常带前导 '/'，与 MongoDB 中存储的裸名不一致。
std::string NormalizeDockerContainerName(const std::string &name) {
  if (!name.empty() && name.front() == '/') {
    return name.substr(1);
  }
  return name;
}

bool ContainerNamesMatch(const std::string &stored_name,
                         const std::string &docker_name) {
  return NormalizeDockerContainerName(stored_name) ==
         NormalizeDockerContainerName(docker_name);
}
constexpr std::string_view kNecessiContainerNamePrefix = "necessi_";

std::string GetEnvWithDefault(const char *key, std::string_view default_value) {
  const char *env_ptr = std::getenv(key);
  if (env_ptr != nullptr) {
    return std::string(env_ptr);
  }
  return std::string(default_value);
}

using google::protobuf::util::JsonParseOptions;
using google::protobuf::util::JsonPrintOptions;
using google::protobuf::util::JsonStringToMessage;
using google::protobuf::util::MessageToJsonString;

JsonPrintOptions NecessiRequestJsonOptions() {
  JsonPrintOptions opts;
  opts.preserve_proto_field_names = true;
  return opts;
}

// 与 MsToNecessiTimeString 对应：解析 necessi 聚合得到的 hour 字符串。
bool NecessiHourStringToMs(const std::string &hour_string, int64_t *out_ms) {
  {
    struct tm tm_buf {};
    char *rest = strptime(hour_string.c_str(), "%Y-%m-%d_%H:%M", &tm_buf);
    if (rest != nullptr && *rest == '\0') {
      tm_buf.tm_isdst = -1;
      time_t const epoch_seconds = mktime(&tm_buf);
      if (epoch_seconds == static_cast<time_t>(-1)) {
        return false;
      }
      *out_ms = static_cast<int64_t>(epoch_seconds) * 1000;
      return true;
    }
  }
  // Mongo 聚合 bucket 取 current_stamp_str 前 13 字节，形如 YYYY-MM-DD_HH
  struct tm tm_hour {};
  char *rest = strptime(hour_string.c_str(), "%Y-%m-%d_%H", &tm_hour);
  if (rest == nullptr || *rest != '\0') {
    return false;
  }
  tm_hour.tm_isdst = -1;
  time_t const epoch_seconds = mktime(&tm_hour);
  if (epoch_seconds == static_cast<time_t>(-1)) {
    return false;
  }
  *out_ms = static_cast<int64_t>(epoch_seconds) * 1000;
  return true;
}

void CopyNecessiCountDataToGreenseer(const necessi::ProductionCountData &src,
                                     ProductionCountResponse *dst) {
  auto *total = dst->mutable_total_metrics();
  total->set_release_count(static_cast<uint32_t>(src.release_count()));
  total->set_failed_count(static_cast<uint32_t>(src.failed_count()));
  total->set_ng_back_count(static_cast<uint32_t>(src.ng_back_count()));
  total->set_oversize_back_count(
      static_cast<uint32_t>(src.oversize_back_count()));
  total->set_rolling_back(static_cast<uint32_t>(src.rolling_back_count()));
  dst->clear_hourly_counts();
  for (const auto &hourly_entry : src.hourly_counts()) {
    auto *row = dst->add_hourly_counts();
    int64_t hour_time_ms = 0;
    if (!hourly_entry.hour().empty() &&
        !NecessiHourStringToMs(hourly_entry.hour(), &hour_time_ms)) {
      LOG(WARNING) << "无法解析 necessi hour 字段: " << hourly_entry.hour();
    }
    row->set_time_ms(hour_time_ms);
    row->set_hour_label(hourly_entry.hour());
    auto *hour_metrics = row->mutable_metrics();
    hour_metrics->set_release_count(
        static_cast<uint32_t>(hourly_entry.release_count()));
    hour_metrics->set_failed_count(
        static_cast<uint32_t>(hourly_entry.failed_count()));
    hour_metrics->set_ng_back_count(
        static_cast<uint32_t>(hourly_entry.ng_back_count()));
    hour_metrics->set_oversize_back_count(
        static_cast<uint32_t>(hourly_entry.oversize_back_count()));
    hour_metrics->set_rolling_back(
        static_cast<uint32_t>(hourly_entry.rolling_back_count()));
  }
}

crow::status ParseWatchdogCountHttpJson(const std::string &response_body,
                                        ProductionCountResponse *res) {
  WatchdogHttpCountResponse env;
  JsonParseOptions options;
  options.ignore_unknown_fields = true;
  auto const parse_status = JsonStringToMessage(response_body, &env, options);
  if (!parse_status.ok()) {
    LOG(ERROR) << "解析产量 API JSON 失败: " << parse_status.ToString();
    return crow::status::BAD_GATEWAY;
  }
  if (!env.success()) {
    LOG(ERROR) << "Watchdog API 错误: " << env.message();
    return crow::status::BAD_REQUEST;
  }
  CopyNecessiCountDataToGreenseer(env.data(), res);
  return crow::status::OK;
}

crow::status ParseWatchdogEfficiencyHttpJson(
    const std::string &response_body, ProductionEfficiencyResponse *res) {
  WatchdogHttpEfficiencyResponse env;
  JsonParseOptions options;
  options.ignore_unknown_fields = true;
  auto const parse_status = JsonStringToMessage(response_body, &env, options);
  if (!parse_status.ok()) {
    LOG(ERROR) << "解析效率 API JSON 失败: " << parse_status.ToString();
    return crow::status::BAD_GATEWAY;
  }
  if (!env.success()) {
    LOG(ERROR) << "Watchdog API 错误: " << env.message();
    return crow::status::BAD_REQUEST;
  }
  res->Clear();
  for (const auto &eff_item : env.data().items()) {
    auto *out_item = res->add_items();
    out_item->set_start_time(eff_item.start_time());
    out_item->set_end_time(eff_item.end_time());
    out_item->set_release_count(eff_item.release_count());
    out_item->set_efficiency(static_cast<double>(eff_item.efficiency()));
  }
  return crow::status::OK;
}

// 与前端原 dayjs.format("YYYY-MM-DD_HH:mm") 一致：按本机时区解释
// instant，再格式化为 necessi QueryCountRequest / QueryEfficiencyRequest
// 所需的 YYYY-MM-DD_HH:mm 字符串。
std::string MsToNecessiTimeString(int64_t time_ms) {
  if (time_ms < 0) {
    time_ms = 0;
  }
  auto const seconds_since_epoch = static_cast<time_t>(time_ms / 1000);
  struct tm tm_buf {};
  if (localtime_r(&seconds_since_epoch, &tm_buf) == nullptr) {
    return {};
  }
  std::array<char, 64> buf{};
  if (strftime(buf.data(), buf.size(), "%Y-%m-%d_%H:%M", &tm_buf) == 0) {
    return {};
  }
  return std::string(buf.data());
}
}  // namespace

bool LoadWorkstationParameterConfig(std::vector<Parameter> &parameters) {
  std::vector<Parameter> tmp;
  bool result = true;
  if (!ParseJsonFromFile(kConfigMutableFile, tmp)) {
    LOG(ERROR) << "解析可修改参数配置文件失败: " << kConfigMutableFile;
    result = false;
  }
  parameters.insert(parameters.end(), tmp.begin(), tmp.end());
  if (!ParseJsonFromFile(kConfigImmutableFile, tmp)) {
    LOG(ERROR) << "解析不可修改参数配置文件失败: " << kConfigImmutableFile;
    result = false;
  }
  parameters.insert(parameters.end(), tmp.begin(), tmp.end());
  return result;
}

void ProcessWorkstationParameter(
    std::vector<Parameter> &parameters,
    const std::vector<std::pair<std::string, std::string>> &parameter_format,
    const CreateWorkstationRequest &req) {
  for (auto &parameter : parameters) {
    for (const auto &param : req.params()) {
      if (param.node_name() == parameter.node_name &&
          param.key() == parameter.param_key) {
        parameter.param_value = param.value();
        parameter.param_type = static_cast<ParameterType>(param.type());
        break;
      }
    }
    for (const auto &[key, value] : parameter_format) {
      std::string const key_str = "{" + key + "}";
      size_t pos = 0;
      while ((pos = parameter.param_value.find(key_str, pos)) !=
             std::string::npos) {
        parameter.param_value.replace(pos, key_str.length(), value);
        pos += value.length();
      }
    }
  }
}

crow::status Server::ListWorkstationHandler(GetWorkstationResponse &res) {
  if (!mongodb_helper_->ListWorkstations(res)) {
    return crow::status::BAD_REQUEST;
  }
  for (auto &workstation : *res.mutable_workstations()) {
    if (!workstation.has_container()) {
      continue;
    }
    auto *container = workstation.mutable_container();
    auto agent_stub = GetAgentStubForWorkstation(workstation.id());
    if (!agent_stub) {
      continue;
    }
    auto context = CreateGrpcClientContext();
    ListContainerStateResult state_result;
    auto status = agent_stub->ListContainerState(
        context.get(), google::protobuf::Empty::default_instance(),
        &state_result);
    if (!status.ok()) {
      continue;
    }
    for (const auto &item : state_result.response().containers()) {
      if (ContainerNamesMatch(container->name(), item.name())) {
        if (item.status() != container->status()) {
          container->set_status(item.status());
          if (!mongodb_helper_->UpsertWorkstationContainer(workstation.id(),
                                                           *container)) {
            LOG(WARNING) << "同步工位容器状态失败: " << workstation.id();
          }
        }
        break;
      }
    }
  }
  return crow::status::OK;
}

crow::status Server::CreateWorkstationHandler(
    const CreateWorkstationRequest &req, CreateWorkstationResponse &res) {
  if (req.vip().empty() || req.vport() <= 0) {
    res.set_message("创建工位时必须提供有效的vip和vport");
    return crow::status::BAD_REQUEST;
  }
  if (!mongodb_helper_->CreateWorkstation(req, res)) {
    return crow::status::BAD_REQUEST;
  }
  const std::string &workstation_id = res.id();
  agent_node_manager_->AddWorkstation(
      workstation_id, WorkstationEndpoint{req.vip(), req.vport()});

  // 初始化工作站参数
  std::vector<Parameter> parameters;
  if (req.has_config_json() && !req.config_json().empty()) {
    if (!ParseJsonFromString(req.config_json(), parameters)) {
      LOG(ERROR) << "解析上传的工作站参数配置失败: " << workstation_id;
      LoadWorkstationParameterConfig(parameters);
    }
  } else if (!LoadWorkstationParameterConfig(parameters)) {
    LOG(ERROR) << "加载工作站参数配置失败: " << workstation_id;
  }
  ProcessWorkstationParameter(parameters, {{"workstation_id", workstation_id}},
                              req);
  if (!mongodb_helper_->UpsertWorkstationParameter(workstation_id,
                                                   parameters)) {
    LOG(ERROR) << "初始化工作站参数失败: " << workstation_id;
  }
  return crow::status::CREATED;
}

crow::status Server::DeleteWorkstationHandler(
    const DeleteWorkstationRequest &req, DeleteWorkstationResponse &res) {
  if (mongodb_helper_->CountContainersByWorkstationId(req.id()) > 0) {
    res.set_message("工位下有容器，不允许删除");
    return crow::status::CONFLICT;
  }
  if (!mongodb_helper_->DeleteWorkstation(req, res)) {
    return crow::status::BAD_REQUEST;
  }
  agent_node_manager_->RemoveWorkstation(req.id());
  if (!mongodb_helper_->DeleteWorkstationParameter(req.id())) {
    LOG(ERROR) << "删除工作站参数失败: " << req.id();
  }
  return crow::status::NO_CONTENT;
}

crow::status Server::UpdateNecessiHandler(const UpdateNecessiRequest &req,
                                          UpdateNecessiResponse &res) {
  WorkstationInfo info;
  if (!mongodb_helper_->GetWorkstation(req.workstation_id(), info)) {
    return crow::status::NOT_FOUND;
  }

  const std::string version = req.version().empty() ? "latest" : req.version();
  const std::string container_name =
      std::string(kNecessiContainerNamePrefix) + info.name() + "_" + version;

  if (info.has_container()) {
    DeleteContainerRequest del_req;
    del_req.set_id(info.container().name());
    del_req.set_workstation_id(req.workstation_id());
    DeleteContainerResponse del_res;
    DeleteContainerHandler(del_req, del_res);
  }

  CreateContainerRequest create_req;
  create_req.set_name(container_name);
  create_req.set_image(std::string(kNecessiImagePrefix) + ":" + version);
  create_req.set_workstation_id(req.workstation_id());
  create_req.set_network(NETWORK_MODE_HOST);
  create_req.set_gpus("all");

  // Volumes
  const std::string host_base =
      GetEnvWithDefault(kNecessiHostPathEnvKey.data(), kDefaultHostPath);
  const std::string container_base = GetEnvWithDefault(
      kNecessiContainerPathEnvKey.data(), kDefaultContainerPath);

  create_req.add_volumes(host_base + "/data/" + info.name() + ":" +
                         container_base + "/data/" + info.id());
  create_req.add_volumes(host_base + "/logs/" + info.name() + ":" +
                         container_base + "/logs/" + info.id());
  create_req.add_volumes(host_base + "/models/:" + container_base + "/models");
  create_req.add_volumes(host_base + "/configs/:" + container_base +
                         "/configs");

  // Env
  for (const auto &env : info.envs()) {
    create_req.add_env(env);
  }
  create_req.add_env("WORKSTATION_ID=" + info.id());

  CreateContainerResponse create_res;
  crow::status status = CreateContainerHandler(create_req, create_res);
  if (status != crow::status::CREATED) {
    res.set_message(create_res.message());
    LOG(ERROR) << "创建 necessi 容器失败: " << create_res.message();
    return status;
  }

  res.set_container_id(create_res.id());

  // Start the container
  StartContainerRequest start_req;
  start_req.set_id(create_res.id());
  start_req.set_workstation_id(req.workstation_id());
  StartContainerResponse start_res;
  status = StartContainerHandler(start_req, start_res);
  if (status != crow::status::OK) {
    res.set_message(start_res.message());
    LOG(ERROR) << "启动 necessi 容器失败: " << start_res.message();
    return status;
  }

  return crow::status::OK;
}

crow::status Server::GetNecessiWatchdogHttpInfo(
    const std::string &workstation_id, std::string &out_ip, uint16_t &port) {
  WorkstationInfo workstation_info;
  if (!mongodb_helper_->GetWorkstation(workstation_id, workstation_info)) {
    LOG(ERROR) << "工位不存在: " << workstation_id;
    return crow::status::NOT_FOUND;
  }

  // necessi watchdog-config.yaml 默认 18010；与 necessi/watchdog/main.py 中
  // WATCHDOG_BACKEND_PORT 对齐。
  int watchdog_port = 18010;
  std::string port_str;
  bool port_from_db = mongodb_helper_->GetWorkstationParamValue(
      workstation_id, kWatchdogNode, "backend_port", port_str);
  if (port_from_db) {
    try {
      watchdog_port = std::stoi(port_str);
    } catch (...) {
      port_from_db = false;
    }
  }
  if (!port_from_db) {
    const char *watchdog_port_env = std::getenv("WATCHDOG_BACKEND_PORT");
    if (watchdog_port_env != nullptr) {
      try {
        watchdog_port = std::stoi(watchdog_port_env);
      } catch (...) {
      }
    }
  }

  if (!workstation_info.vip().empty()) {
    out_ip = workstation_info.vip();
  } else {
    LOG(ERROR) << "工位缺少VIP: " << workstation_id;
    return crow::status::NOT_FOUND;
  }
  port = static_cast<uint16_t>(watchdog_port);
  return crow::status::OK;
}

crow::status Server::QueryProductionCountHandler(
    const QueryProductionCountRequest &req, ProductionCountResponse &res) {
  std::string host_ip;
  uint16_t http_port = 0;
  crow::status const status =
      GetNecessiWatchdogHttpInfo(req.workstation_id(), host_ip, http_port);
  if (status != crow::status::OK) {
    return status;
  }

  std::string const api_url = "http://" + host_ip + ":" +
                              std::to_string(http_port) +
                              "/api/grab_data/counts";

  necessi::QueryCountRequest count_req;
  count_req.set_start_time(MsToNecessiTimeString(req.start_time_ms()));
  count_req.set_end_time(MsToNecessiTimeString(req.end_time_ms()));
  std::string request_body;
  auto const ser = MessageToJsonString(count_req, &request_body,
                                       NecessiRequestJsonOptions());
  if (!ser.ok()) {
    LOG(ERROR) << "序列化 QueryCountRequest 失败: " << ser.ToString();
    return crow::status::INTERNAL_SERVER_ERROR;
  }

  std::string response_body;
  if (!HttpClient::Post(api_url, request_body, response_body)) {
    LOG(ERROR) << "调用 watchdog API 失败: " << api_url;
    return crow::status::BAD_GATEWAY;
  }

  return ParseWatchdogCountHttpJson(response_body, &res);
}

crow::status Server::QueryProductionEfficiencyHandler(
    const QueryProductionEfficiencyRequest &req,
    ProductionEfficiencyResponse &res) {
  std::string host_ip;
  uint16_t http_port = 0;
  crow::status const status =
      GetNecessiWatchdogHttpInfo(req.workstation_id(), host_ip, http_port);
  if (status != crow::status::OK) {
    return status;
  }

  std::string const api_url = "http://" + host_ip + ":" +
                              std::to_string(http_port) +
                              "/api/grab_data/efficiency";

  int const split = req.efficiency_split() > 0 ? req.efficiency_split() : 5;
  necessi::QueryEfficiencyRequest eff_req;
  eff_req.set_start_time(MsToNecessiTimeString(req.start_time_ms()));
  eff_req.set_end_time(MsToNecessiTimeString(req.end_time_ms()));
  eff_req.set_efficiency_split(split);
  std::string request_body;
  auto const ser =
      MessageToJsonString(eff_req, &request_body, NecessiRequestJsonOptions());
  if (!ser.ok()) {
    LOG(ERROR) << "序列化 QueryEfficiencyRequest 失败: " << ser.ToString();
    return crow::status::INTERNAL_SERVER_ERROR;
  }

  std::string response_body;
  if (!HttpClient::Post(api_url, request_body, response_body)) {
    LOG(ERROR) << "调用 watchdog API 失败: " << api_url;
    return crow::status::BAD_GATEWAY;
  }

  return ParseWatchdogEfficiencyHttpJson(response_body, &res);
}

crow::status Server::QueryProductionReportsHandler(
    const QueryProductionReportsRequest &req, ProductionReportsResponse &res) {
  if (!mongodb_helper_->GetProductionHourlyReports(req, res)) {
    return crow::status::BAD_REQUEST;
  }
  return crow::status::OK;
}

crow::status Server::QueryProductionPeakHandler(
    const QueryProductionPeakRequest &req, ProductionPeakResponse &res) {
  if (!mongodb_helper_->GetProductionPeakReports(req, res)) {
    return crow::status::BAD_REQUEST;
  }
  return crow::status::OK;
}

void Server::RegisterWorkstationAPI() {
  CROW_ROUTE((*app_), "/api/workstations")
  ([this] {
    return GetHandler<GetWorkstationResponse>(
        [this](GetWorkstationResponse &res) {
          return ListWorkstationHandler(res);
        });
  });

  CROW_ROUTE((*app_), "/api/workstation")
      .methods("POST"_method)([this](const crow::request &req) {
        return PostHandler<CreateWorkstationRequest, CreateWorkstationResponse>(
            req, [this](const CreateWorkstationRequest &req,
                        CreateWorkstationResponse &res) {
              return CreateWorkstationHandler(req, res);
            });
      });

  CROW_ROUTE((*app_), "/api/workstation/delete")
      .methods("POST"_method)([this](const crow::request &req) {
        return PostHandler<DeleteWorkstationRequest, DeleteWorkstationResponse>(
            req, [this](const DeleteWorkstationRequest &req,
                        DeleteWorkstationResponse &res) {
              return DeleteWorkstationHandler(req, res);
            });
      });

  CROW_ROUTE((*app_), "/api/necessi/deploy")
      .methods("POST"_method)([this](const crow::request &req) {
        return PostHandler<UpdateNecessiRequest, UpdateNecessiResponse>(
            req, [this](const UpdateNecessiRequest &req,
                        UpdateNecessiResponse &res) {
              return UpdateNecessiHandler(req, res);
            });
      });

  // 生产数据查询
  CROW_ROUTE((*app_), "/api/workstation/production/counts")
      .methods("POST"_method)([this](const crow::request &req) {
        return PostHandler<QueryProductionCountRequest,
                           ProductionCountResponse>(
            req, [this](const QueryProductionCountRequest &req,
                        ProductionCountResponse &res) {
              return QueryProductionCountHandler(req, res);
            });
      });

  CROW_ROUTE((*app_), "/api/workstation/production/efficiency")
      .methods("POST"_method)([this](const crow::request &req) {
        return PostHandler<QueryProductionEfficiencyRequest,
                           ProductionEfficiencyResponse>(
            req, [this](const QueryProductionEfficiencyRequest &req,
                        ProductionEfficiencyResponse &res) {
              return QueryProductionEfficiencyHandler(req, res);
            });
      });

  CROW_ROUTE((*app_), "/api/workstation/production/reports")
      .methods("POST"_method)([this](const crow::request &req) {
        return PostHandler<QueryProductionReportsRequest,
                           ProductionReportsResponse>(
            req, [this](const QueryProductionReportsRequest &req,
                        ProductionReportsResponse &res) {
              return QueryProductionReportsHandler(req, res);
            });
      });
  CROW_ROUTE((*app_), "/api/workstation/production/peak")
      .methods("POST"_method)([this](const crow::request &req) {
        return PostHandler<QueryProductionPeakRequest, ProductionPeakResponse>(
            req, [this](const QueryProductionPeakRequest &req,
                        ProductionPeakResponse &res) {
              return QueryProductionPeakHandler(req, res);
            });
      });
}
}  // namespace greenseer
