#include "docker_client.hpp"

#include "absl/log/log.h"
#include "crow.h"
#include "google/protobuf/util/json_util.h"

namespace greenseer {

// 静态成员定义
thread_local std::unique_ptr<ThreadLocalCurlHandle>
    ThreadLocalCurlHandle::instance_;
std::mutex DockerClient::instance_mutex_;
std::unique_ptr<DockerClient> DockerClient::instance_;

// ThreadLocalCurlHandle 实现
ThreadLocalCurlHandle::ThreadLocalCurlHandle() : curl_(curl_easy_init()) {
  if (curl_ != nullptr) {
    // 启用连接复用
    curl_easy_setopt(curl_, CURLOPT_TCP_KEEPALIVE, 1L);
    curl_easy_setopt(curl_, CURLOPT_TCP_KEEPIDLE, 120L);
    curl_easy_setopt(curl_, CURLOPT_TCP_KEEPINTVL, 60L);

    // 设置超时
    curl_easy_setopt(curl_, CURLOPT_TIMEOUT, 30L);
    curl_easy_setopt(curl_, CURLOPT_CONNECTTIMEOUT, 10L);

    // 禁用SSL验证（用于本地Docker socket）
    curl_easy_setopt(curl_, CURLOPT_SSL_VERIFYPEER, 0L);
    curl_easy_setopt(curl_, CURLOPT_SSL_VERIFYHOST, 0L);
  }
}

ThreadLocalCurlHandle::~ThreadLocalCurlHandle() {
  if (curl_ != nullptr) {
    curl_easy_cleanup(curl_);
  }
}

void ThreadLocalCurlHandle::Reset() {
  if (curl_ != nullptr) {
    curl_easy_reset(curl_);
    // 重新设置默认选项
    curl_easy_setopt(curl_, CURLOPT_TCP_KEEPALIVE, 1L);
    curl_easy_setopt(curl_, CURLOPT_TCP_KEEPIDLE, 120L);
    curl_easy_setopt(curl_, CURLOPT_TCP_KEEPINTVL, 60L);
    curl_easy_setopt(curl_, CURLOPT_TIMEOUT, 30L);
    curl_easy_setopt(curl_, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl_, CURLOPT_SSL_VERIFYPEER, 0L);
    curl_easy_setopt(curl_, CURLOPT_SSL_VERIFYHOST, 0L);
  }
}

// 获取线程本地CURL句柄
ThreadLocalCurlHandle &ThreadLocalCurlHandle::GetInstance() {
  if (!instance_) {
    instance_ = std::make_unique<ThreadLocalCurlHandle>();
  }
  return *instance_;
}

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

// URL参数类型
using UrlParams = std::vector<std::pair<std::string, std::string>>;

// URL格式化函数
std::string UrlFormat(const std::string &url, const UrlParams &url_params) {
  std::string result = url;
  for (const auto &[key, value] : url_params) {
    const std::string key_str = "{" + key + "}";
    result = result.replace(result.find(key_str), key_str.length(),
                            UrlEncode(value));
  }
  return result;
}

int DockerClient::PerformRequest(const std::string &endpoint,
                                 const std::string &method,
                                 const std::string &post_data,
                                 std::string *response,
                                 const std::string &auth) {
  std::string response_data;

  // 获取线程本地的CURL句柄
  auto &curl_handle = ThreadLocalCurlHandle::GetInstance();
  CURL *curl = curl_handle.GetHandle();

  if (curl == nullptr) {
    LOG(ERROR) << "Failed to get CURL handle";
    return 500;
  }

  // 重置CURL句柄状态
  curl_handle.Reset();

  // 构建URL
  std::string url;
  if (docker_host_.find("unix://") == 0) {
    const std::string socket_path = docker_host_.substr(7);
    curl_easy_setopt(curl, CURLOPT_UNIX_SOCKET_PATH, socket_path.c_str());
    url = kDockerHostHttp + endpoint;
  } else {
    url = docker_host_ + endpoint;
  }

  curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
  curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, WriteCallback);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response_data);

  // 设置HTTP方法
  if (method == "POST") {
    curl_easy_setopt(curl, CURLOPT_POST, 1L);
    if (!post_data.empty()) {
      curl_easy_setopt(curl, CURLOPT_POSTFIELDS, post_data.c_str());
    } else {
      curl_easy_setopt(curl, CURLOPT_POSTFIELDS, "");
    }
  } else if (method != "GET") {
    curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, method.c_str());
    if (!post_data.empty() && method != "DELETE") {
      curl_easy_setopt(curl, CURLOPT_POSTFIELDS, post_data.c_str());
    }
  }

  // 设置HTTP头
  struct curl_slist *headers = nullptr;
  if ((method == "POST" || method == "PUT") && !post_data.empty()) {
    headers = curl_slist_append(headers, "Content-Type: application/json");
  }
  if (!auth.empty()) {
    const auto base64 = crow::utility::base64encode(auth, auth.size());
    headers = curl_slist_append(
        headers, (std::string("X-Registry-Auth: ") + base64).c_str());
  }
  curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);

  // 执行请求
  const CURLcode res = curl_easy_perform(curl);

  // 获取状态码
  int http_status_code = 500;
  if (res == CURLE_OK) {
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_status_code);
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

DockerClient::DockerClient(std::string host) : docker_host_(std::move(host)) {}

// 获取单例实例
DockerClient &DockerClient::GetInstance(std::string host) {
  // 双重检查锁
  if (!instance_) {
    const std::lock_guard<std::mutex> lock(instance_mutex_);
    if (!instance_) {
      // 确保CURL全局状态只初始化一次
      static bool curl_initialized = false;
      if (!curl_initialized) {
        curl_global_init(CURL_GLOBAL_DEFAULT);
        curl_initialized = true;
      }
      instance_ =
          std::unique_ptr<DockerClient>(new DockerClient(std::move(host)));
    }
  }
  return *instance_;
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
  std::string response;
  const int http_status_code =
      PerformRequest(kDockerEndpointList, "GET", "", &response);
  result.set_code(http_status_code);
  const crow::json::rvalue data = crow::json::load(response);
  auto *resp = result.mutable_response();
  if (http_status_code == crow::status::OK) {
    for (const auto &item : data) {
      auto *container = resp->add_containers();
      container->set_id(item["Id"].s());
      const auto &names = item["Names"];
      if (names.size() > 0) {
        std::string docker_name = names[0].s();
        if (!docker_name.empty() && docker_name.front() == '/') {
          docker_name.erase(docker_name.begin());
        }
        container->set_name(docker_name);
      }

      // NOTE 停止容器后如果短时间内再次枚举得到的仍然是正在运行
      // Inspect没有此问题
      InspectContainerStateResult state_result;
      InspectContainer(container->name(), state_result);
      if (state_result.code() == crow::status::OK) {
        container->set_status(state_result.status());
      } else {
        container->set_status(ConvertStringToContainerState(item["State"].s()));
      }
    }
  } else {
    resp->set_message(data["message"].s());
  }
}

void DockerClient::InspectContainer(const std::string &name,
                                    InspectContainerStateResult &result) {
  const std::string endpoint =
      UrlFormat(kDockerEndpointInspect, {{"name", name}});

  std::string response;
  const int http_status_code = PerformRequest(endpoint, "GET", "", &response);
  result.set_code(http_status_code);
  const crow::json::rvalue data = crow::json::load(response);
  if (http_status_code == crow::status::OK) {
    result.set_status(
        ConvertStringToContainerState(data["State"]["Status"].s()));
  } else {
    result.set_message(data["message"].s());
  }
}

std::string NetworkEnumModeToString(NetworkMode network) {
  switch (network) {
    case NETWORK_MODE_BRIDGE:
      return "bridge";
    case NETWORK_MODE_HOST:
      return "host";
    case NETWORK_MODE_NONE:
    default:
      return "none";
  }
}
// 创建容器
void DockerClient::CreateContainer(const CreateContainerRequest &container_info,
                                   CreateContainerResult &result) {
  const std::string endpoint =
      UrlFormat(kDockerEndpointCreate, {{"name", container_info.name()}});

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
  }
  if (!container_info.volumes().empty()) {
    host_config["Binds"] = std::vector<std::string>(
        container_info.volumes().begin(), container_info.volumes().end());
  }
  if (container_info.memory() > 0) {
    host_config["Memory"] = container_info.memory() * kMB;
  }
  host_config["NetworkMode"] =
      NetworkEnumModeToString(container_info.network());
  if (!container_info.restart().empty()) {
    crow::json::wvalue restart_policy;
    restart_policy["Name"] = container_info.restart();
    host_config["RestartPolicy"] = std::move(restart_policy);
  }
  if (container_info.shm_size() > 0) {
    host_config["ShmSize"] = container_info.shm_size() * kMB;
  }
  // 设置NVIDIA GPU支持
  if (container_info.gpus() == "all") {
    crow::json::wvalue device_request;
    device_request["Driver"] = "";
    device_request["Count"] = -1;
    device_request["Capabilities"] =
        std::vector<std::vector<std::string>>{{"gpu"}};
    host_config["DeviceRequests"] =
        std::vector<crow::json::wvalue>{device_request};
  }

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
      UrlFormat(kDockerEndpointStart, {{"id", container_info.id()}});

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
      UrlFormat(kDockerEndpointStop, {{"id", container_info.id()}});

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

// 重启容器
void DockerClient::RestartContainer(
    const RestartContainerRequest &container_info,
    RestartContainerResult &result) {
  const std::string endpoint =
      UrlFormat(kDockerEndpointRestart, {{"id", container_info.id()}});

  std::string response;
  const int http_status_code = PerformRequest(endpoint, "POST", "", &response);

  result.set_code(http_status_code);
  auto *resp = result.mutable_response();
  if (http_status_code != crow::status::NO_CONTENT) {
    const crow::json::rvalue data = crow::json::load(response);
    resp->set_message(data["message"].s());
  }
}

// 删除容器
void DockerClient::DeleteContainer(const DeleteContainerRequest &container_info,
                                   DeleteContainerResult &result) {
  const std::string endpoint =
      UrlFormat(kDockerEndpointDelete, {{"id", container_info.id()}});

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

void DockerClient::ListImage(const ListDockerImageRequest &req,
                             ListDockerImageResult &result) {
  const std::string endpoint = UrlFormat(kDockerEndpointImageList, {});

  std::string response;
  const int http_status_code = PerformRequest(endpoint, "GET", "", &response);

  result.set_code(http_status_code);
  if (http_status_code == crow::status::OK) {
    const crow::json::rvalue data = crow::json::load(response);
    for (const auto &item : data) {
      const auto tags = item["RepoTags"];
      for (const auto &tag : tags) {
        const auto tag_str_crow = tag.s();
        const std::string_view tag_str{tag_str_crow.begin(),
                                       tag_str_crow.size()};
        if (req.has_prefix_filter()) {
          if (req.prefix_filter() !=
              tag_str.substr(0, req.prefix_filter().size())) {
            continue;
          }
        }
        result.add_tag()->assign(tag_str);
      }
    }
  }
}

void DockerClient::CreateImage(const CreateDockerImageRequest &req,
                               CreateDockerImageResult &result) {
  const std::string endpoint =
      UrlFormat(kDockerEndpointImageCreate,
                {{"fromImage", req.image()}, {"tag", req.tag()}});

  const int http_status_code =
      PerformRequest(endpoint, "POST", "", nullptr, req.auth());
  result.set_code(http_status_code);
}

}  // namespace greenseer
