#include "docker_client.hpp"

#include "absl/log/log.h"
#include "crow.h"
#include "google/protobuf/util/json_util.h"

namespace greenseer {

// Struct to encapsulate path parameters
struct PathParams {
  std::vector<std::pair<std::string, std::string>> params;
};

// Struct to encapsulate query parameters
struct QueryParams {
  std::vector<std::pair<std::string, std::string>> params;
};

// 回调函数，用于处理HTTP响应
size_t WriteCallback(void *contents, size_t size, size_t nmemb,
                     std::string *response) {
  const size_t total_size = size * nmemb;
  response->append(static_cast<char *>(contents), total_size);
  return total_size;
}

// URL编码函数
std::string UrlEncode(const std::string &value) {
  CURL *curl = curl_easy_init();
  if (curl != nullptr) {
    char *output =
        curl_easy_escape(curl, value.c_str(), static_cast<int>(value.length()));
    if (output != nullptr) {
      std::string result(output);
      curl_free(output);
      curl_easy_cleanup(curl);
      return result;
    }
    curl_easy_cleanup(curl);
  }
  return value;
}

std::string UrlFormat(
    const std::string &url,
    const PathParams &path_params,
    const QueryParams &query_params) {
  std::string result = url;
  for (const auto &[key, value] : path_params.params) {
    const std::string key_str = "{" + key + "}";
    result = result.replace(result.find(key_str), key_str.length(),
                            UrlEncode(value));
  }
  if (query_params.params.empty()) {
    return result;
  }

  std::string query_string;
  for (const auto &[key, value] : query_params.params) {
    if (!query_string.empty()) {
      query_string += "&";
    }
    query_string += key + "=" + UrlEncode(value);
  }

  return result + "?" + query_string;
}

int DockerClient::PerformRequest(const std::string &endpoint,
                                 const std::string &method,
                                 const std::string &post_data,
                                 std::string *response) {
  std::string response_data;

  // 构建URL
  std::string url;
  if (docker_host_.find("unix://") == 0) {
    std::string const socketPath = docker_host_.substr(7);
    curl_easy_setopt(curl_, CURLOPT_UNIX_SOCKET_PATH, socketPath.c_str());
    url = kDockerHostHttp + endpoint;
  } else {
    url = docker_host_ + endpoint;
  }

  curl_easy_setopt(curl_, CURLOPT_URL, url.c_str());
  curl_easy_setopt(curl_, CURLOPT_WRITEFUNCTION, WriteCallback);
  curl_easy_setopt(curl_, CURLOPT_WRITEDATA, &response_data);

  // 设置HTTP方法
  if (method == "POST") {
    curl_easy_setopt(curl_, CURLOPT_POST, 1L);
    if (!post_data.empty()) {
      curl_easy_setopt(curl_, CURLOPT_POSTFIELDS, post_data.c_str());
    } else {
      curl_easy_setopt(curl_, CURLOPT_POSTFIELDS, "");
    }
  } else if (method != "GET") {
    curl_easy_setopt(curl_, CURLOPT_CUSTOMREQUEST, method.c_str());
    if (!post_data.empty() && method != "DELETE") {
      curl_easy_setopt(curl_, CURLOPT_POSTFIELDS, post_data.c_str());
    }
  }

  // 设置HTTP头
  struct curl_slist *headers = nullptr;
  if ((method == "POST" || method == "PUT") && !post_data.empty()) {
    headers = curl_slist_append(headers, "Content-Type: application/json");
  }
  curl_easy_setopt(curl_, CURLOPT_HTTPHEADER, headers);

  // 执行请求
  CURLcode const res = curl_easy_perform(curl_);

  // 获取状态码
  int http_status_code = 500;
  if (res == CURLE_OK) {
    curl_easy_getinfo(curl_, CURLINFO_RESPONSE_CODE, &http_status_code);
  } else {
    LOG(ERROR) << curl_easy_strerror(res);
  }

  // 清理
  if (headers != nullptr) {
    curl_slist_free_all(headers);
  }

  // 返回响应数据
  if (response != nullptr) {
    *response = response_data;
  }

  LOG(INFO) << "endpoint:" << endpoint;
  LOG(INFO) << "method:" << method;
  LOG(INFO) << "post_data:" << post_data;
  LOG(INFO) << "http_status_code:" << http_status_code;
  LOG(INFO) << "response_data:"
            << (response_data.length() > 20
                    ? response_data.substr(0, 20) + "..."
                    : response_data);

  return http_status_code;
}

DockerClient::DockerClient(std::string host)
    : curl_(curl_easy_init()), docker_host_(std::move(host)) {}

DockerClient::~DockerClient() {
  if (curl_ != nullptr) {
    curl_easy_cleanup(curl_);
  }
}

ContainerState ConvertStringToContainerState(const std::string &status) {
  if (status == kDockerContainerStateCreated) {
    return CONTAINER_STATE_CREATED;
  }
  if (status == kDockerContainerStateRestarting) {
    return CONTAINER_STATE_RESTARTING;
  }
  if (status == kDockerContainerStateRunning) {
    return CONTAINER_STATE_RUNNING;
  }
  if (status == kDockerContainerStateRemoving) {
    return CONTAINER_STATE_REMOVING;
  }
  if (status == kDockerContainerStatePaused) {
    return CONTAINER_STATE_PAUSED;
  }
  if (status == kDockerContainerStateExited) {
    return CONTAINER_STATE_EXITED;
  }
  if (status == kDockerContainerStateDead) {
    return CONTAINER_STATE_DEAD;
  }
  return CONTAINER_STATE_UNSPECIFIED;
}

// 获取容器列表
void DockerClient::ListContainerState(ListContainerStateResult &result) {
  const std::string &endpoint = kDockerEndpointList;

  std::string response;
  const int http_status_code = PerformRequest(endpoint, "GET", "", &response);
  result.set_code(http_status_code);
  const crow::json::rvalue data = crow::json::load(response);
  auto *resp = result.mutable_response();
  if (http_status_code == crow::status::OK) {
    for (const auto &item : data) {
      auto *container = resp->add_containers();
      container->set_id(item["Id"].s());
      const auto &names = item["Names"];
      if (names.size() > 0) {
        container->set_name(names[0].s());
      }
      container->set_status(ConvertStringToContainerState(item["State"].s()));
    }
  } else {
    resp->set_message(data["message"].s());
  }
}

// 创建容器
void DockerClient::CreateContainer(const CreateContainerRequest &container_info,
                                   CreateContainerResult &result) {
  std::string const endpoint =
      UrlFormat(kDockerEndpointCreate, PathParams{}, QueryParams{{{"name", container_info.name()}}});

  // 设置POST数据
  crow::json::wvalue post_data;
  post_data["Image"] = container_info.image();
  if (!container_info.cmd().empty()) {
    post_data["Cmd"] = std::vector<std::string>(container_info.cmd().begin(),
                                                container_info.cmd().end());
  }
  if (!container_info.env().empty()) {
    post_data["Env"] = std::vector<std::string>(container_info.env().begin(),
                                                container_info.env().end());
  }
  post_data["HostConfig"] = crow::json::wvalue::object();
  auto &host_config = post_data["HostConfig"];
  const auto &cpus = container_info.cpus();
  if (!cpus.empty()) {
    std::string cpus_str;
    for (size_t i = 0; i < cpus.size(); ++i) {
      if (i != 0U) {
        cpus_str += ',';
      }
      cpus_str += cpus.at(static_cast<int>(i));
    }
    host_config["CpusetCpus"] = cpus_str;
    host_config["CpusetMems"] = cpus_str;
  }
  if (!container_info.volumes().empty()) {
    host_config["Binds"] = std::vector<std::string>(
        container_info.volumes().begin(), container_info.volumes().end());
  }
  host_config["Memory"] = container_info.memory() * kMB;
  const std::string data_str = post_data.dump();
  std::string response;
  const int http_status_code =
      PerformRequest(endpoint, "POST", data_str, &response);

  result.set_code(http_status_code);
  const crow::json::rvalue data = crow::json::load(response);
  auto *resp = result.mutable_response();
  if (http_status_code == crow::status::CREATED) {
    resp->set_id(data["Id"].s());
  } else {
    resp->set_message(data["message"].s());
  }
}

// 启动容器
void DockerClient::StartContainer(const StartContainerRequest &container_info,
                                  StartContainerResult &result) {
  const std::string endpoint =
      UrlFormat(kDockerEndpointStart, PathParams{{{"id", container_info.id()}}}, QueryParams{});

  std::string response;
  const int http_status_code = PerformRequest(endpoint, "POST", "", &response);

  result.set_code(http_status_code);
  auto *resp = result.mutable_response();
  if (http_status_code != crow::status::NO_CONTENT &&
      http_status_code != crow::status::NOT_MODIFIED) {
    const crow::json::rvalue data = crow::json::load(response);
    resp->set_message(data["message"].s());
  }
}

// 停止容器
void DockerClient::StopContainer(const StopContainerRequest &container_info,
                                 StopContainerResult &result) {
  const std::string endpoint =
      UrlFormat(kDockerEndpointStop, PathParams{{{"id", container_info.id()}}}, QueryParams{});

  std::string response;
  const int http_status_code = PerformRequest(endpoint, "POST", "", &response);

  result.set_code(http_status_code);
  auto *resp = result.mutable_response();
  if (http_status_code != crow::status::NO_CONTENT &&
      http_status_code != crow::status::NOT_MODIFIED) {
    const crow::json::rvalue data = crow::json::load(response);
    resp->set_message(data["message"].s());
  }
}

// 删除容器
void DockerClient::DeleteContainer(const DeleteContainerRequest &container_info,
                                   DeleteContainerResult &result) {
  const std::string endpoint =
      UrlFormat(kDockerEndpointDelete, PathParams{{{"id", container_info.id()}}}, QueryParams{});

  std::string response;
  const int http_status_code =
      PerformRequest(endpoint, "DELETE", "", &response);

  result.set_code(http_status_code);
  auto *resp = result.mutable_response();
  if (http_status_code != crow::status::NO_CONTENT) {
    const crow::json::rvalue data = crow::json::load(response);
    resp->set_message(data["message"].s());
  }
}

} // namespace greenseer
