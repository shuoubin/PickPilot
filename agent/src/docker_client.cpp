#include "docker_client.hpp"

#include "absl/log/log.h"
#include "crow.h"
#include "google/protobuf/util/json_util.h"

namespace greenseer {

// 回调函数，用于处理HTTP响应
size_t WriteCallback(void *contents, size_t size, size_t nmemb,
                     std::string *response) {
  const size_t totalSize = size * nmemb;
  response->append(static_cast<char *>(contents), totalSize);
  return totalSize;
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

int DockerClient::PerformRequest(const std::string &endpoint,
                                 const std::string &method,
                                 const std::string &postData,
                                 std::string *response) {
  std::string responseData;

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
  curl_easy_setopt(curl_, CURLOPT_WRITEDATA, &responseData);

  // 设置HTTP方法
  if (method == "POST") {
    curl_easy_setopt(curl_, CURLOPT_POST, 1L);
    if (!postData.empty()) {
      curl_easy_setopt(curl_, CURLOPT_POSTFIELDS, postData.c_str());
    } else {
      curl_easy_setopt(curl_, CURLOPT_POSTFIELDS, "");
    }
  } else if (method != "GET") {
    curl_easy_setopt(curl_, CURLOPT_CUSTOMREQUEST, method.c_str());
    if (!postData.empty() && method != "DELETE") {
      curl_easy_setopt(curl_, CURLOPT_POSTFIELDS, postData.c_str());
    }
  }

  // 设置HTTP头
  struct curl_slist *headers = nullptr;
  if ((method == "POST" || method == "PUT") && !postData.empty()) {
    headers = curl_slist_append(headers, "Content-Type: application/json");
  }
  curl_easy_setopt(curl_, CURLOPT_HTTPHEADER, headers);

  // 执行请求
  CURLcode const res = curl_easy_perform(curl_);

  // 获取状态码
  int httpStatusCode = 500;
  if (res == CURLE_OK) {
    curl_easy_getinfo(curl_, CURLINFO_RESPONSE_CODE, &httpStatusCode);
  } else {
    LOG(ERROR) << curl_easy_strerror(res);
  }

  // 清理
  if (headers != nullptr) {
    curl_slist_free_all(headers);
  }

  // 返回响应数据
  if (response != nullptr) {
    *response = responseData;
  }

  LOG(INFO) << "endpoint:" << endpoint;
  LOG(INFO) << "method:" << method;
  LOG(INFO) << "postData:" << postData;
  LOG(INFO) << "httpStatusCode:" << httpStatusCode;
  LOG(INFO) << "responseData:"
            << (responseData.length() > 20 ? responseData.substr(0, 20) + "..."
                                           : responseData);

  return httpStatusCode;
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
  const std::string& endpoint = kDockerEndpointList;

  std::string response;
  const int httpStatusCode = PerformRequest(endpoint, "GET", "", &response);
  result.set_code(httpStatusCode);
  const crow::json::rvalue data = crow::json::load(response);
  auto *resp = result.mutable_response();
  if (httpStatusCode == crow::status::OK) {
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
void DockerClient::CreateContainer(const CreateContainerRequest &containerInfo,
                                   CreateContainerResult &result) {
  std::string endpoint = kDockerEndpointCreate;

  // 添加name查询参数
  if (!containerInfo.name().empty()) {
    endpoint += "?name=" + UrlEncode(containerInfo.name());
  }

  // 设置POST数据
  crow::json::wvalue postData;
  postData["Image"] = containerInfo.image();
  if (!containerInfo.cmd().empty()) {
    postData["Cmd"] = std::vector<std::string>(containerInfo.cmd().begin(),
                                               containerInfo.cmd().end());
  }
  if (!containerInfo.env().empty()) {
    postData["Env"] = std::vector<std::string>(containerInfo.env().begin(),
                                               containerInfo.env().end());
  }
  postData["HostConfig"] = crow::json::wvalue::object();
  auto &hostConfig = postData["HostConfig"];
  const auto &cpus = containerInfo.cpus();
  if (!cpus.empty()) {
    std::string cpus_str;
    for (size_t i = 0; i < cpus.size(); ++i) {
      if (i != 0U) {
        cpus_str += ',';
      }
      cpus_str += cpus.at(static_cast<int>(i));
    }
    hostConfig["CpusetCpus"] = cpus_str;
    hostConfig["CpusetMems"] = cpus_str;
  }
  if (!containerInfo.volumes().empty()) {
    hostConfig["Binds"] = std::vector<std::string>(
        containerInfo.volumes().begin(), containerInfo.volumes().end());
  }
  hostConfig["Memory"] =
      containerInfo.memory() * MB;
  const std::string data_str = postData.dump();
  std::string response;
  const int httpStatusCode =
      PerformRequest(endpoint, "POST", data_str, &response);

  result.set_code(httpStatusCode);
  const crow::json::rvalue data = crow::json::load(response);
  auto *resp = result.mutable_response();
  if (httpStatusCode == crow::status::CREATED) {
    resp->set_id(data["Id"].s());
  } else {
    resp->set_message(data["message"].s());
  }
}

// 启动容器
void DockerClient::StartContainer(const StartContainerRequest &containerInfo,
                                  StartContainerResult &result) {
  const std::string endpoint =
      "/containers/" + UrlEncode(containerInfo.id()) + "/start";

  std::string response;
  const int httpStatusCode = PerformRequest(endpoint, "POST", "", &response);

  result.set_code(httpStatusCode);
  auto *resp = result.mutable_response();
  if (httpStatusCode != crow::status::NO_CONTENT && httpStatusCode != crow::status::NOT_MODIFIED) {
    const crow::json::rvalue data = crow::json::load(response);
    resp->set_message(data["message"].s());
  }
}

// 停止容器
void DockerClient::StopContainer(const StopContainerRequest &containerInfo,
                                 StopContainerResult &result) {
  const std::string endpoint =
      "/containers/" + UrlEncode(containerInfo.id()) + "/stop";

  std::string response;
  const int httpStatusCode = PerformRequest(endpoint, "POST", "", &response);

  result.set_code(httpStatusCode);
  auto *resp = result.mutable_response();
  if (httpStatusCode != crow::status::NO_CONTENT && httpStatusCode != crow::status::NOT_MODIFIED) {
    const crow::json::rvalue data = crow::json::load(response);
    resp->set_message(data["message"].s());
  }
}

// 删除容器
void DockerClient::DeleteContainer(const DeleteContainerRequest &containerInfo,
                                   DeleteContainerResult &result) {
  const std::string endpoint = "/containers/" + UrlEncode(containerInfo.id());

  std::string response;
  const int httpStatusCode = PerformRequest(endpoint, "DELETE", "", &response);

  result.set_code(httpStatusCode);
  auto *resp = result.mutable_response();
  if (httpStatusCode != crow::status::NO_CONTENT) {
    const crow::json::rvalue data = crow::json::load(response);
    resp->set_message(data["message"].s());
  }
}

} // namespace greenseer
