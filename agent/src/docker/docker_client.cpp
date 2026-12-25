#include "docker_client.hpp"

#include <absl/log/log.h>
#include <crow/common.h>
#include <crow/json.h>
#include <curl/curl.h>
#include <curl/easy.h>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "name_util.hpp"

namespace greenseer {

thread_local std::unique_ptr<ThreadLocalCurlHandle>
    ThreadLocalCurlHandle::instance_;
std::mutex DockerClient::instance_mutex_;
std::unique_ptr<DockerClient> DockerClient::instance_;

ThreadLocalCurlHandle::ThreadLocalCurlHandle() : curl_(curl_easy_init()) {
  if (curl_ == nullptr) {
    return;
  }
  curl_easy_setopt(curl_, CURLOPT_TCP_KEEPALIVE, 1L);
  curl_easy_setopt(curl_, CURLOPT_TCP_KEEPIDLE, 120L);
  curl_easy_setopt(curl_, CURLOPT_TCP_KEEPINTVL, 60L);
  curl_easy_setopt(curl_, CURLOPT_TIMEOUT, 30L);
  curl_easy_setopt(curl_, CURLOPT_CONNECTTIMEOUT, 10L);
  // 本地 docker socket 无需 SSL 校验
  curl_easy_setopt(curl_, CURLOPT_SSL_VERIFYPEER, 0L);
  curl_easy_setopt(curl_, CURLOPT_SSL_VERIFYHOST, 0L);
}

ThreadLocalCurlHandle::~ThreadLocalCurlHandle() {
  if (curl_ != nullptr) {
    curl_easy_cleanup(curl_);
  }
}

void ThreadLocalCurlHandle::Reset() {
  if (curl_ == nullptr) {
    return;
  }
  curl_easy_reset(curl_);
  curl_easy_setopt(curl_, CURLOPT_TCP_KEEPALIVE, 1L);
  curl_easy_setopt(curl_, CURLOPT_TCP_KEEPIDLE, 120L);
  curl_easy_setopt(curl_, CURLOPT_TCP_KEEPINTVL, 60L);
  curl_easy_setopt(curl_, CURLOPT_TIMEOUT, 30L);
  curl_easy_setopt(curl_, CURLOPT_CONNECTTIMEOUT, 10L);
  curl_easy_setopt(curl_, CURLOPT_SSL_VERIFYPEER, 0L);
  curl_easy_setopt(curl_, CURLOPT_SSL_VERIFYHOST, 0L);
}

ThreadLocalCurlHandle &ThreadLocalCurlHandle::GetInstance() {
  if (!instance_) {
    instance_ = std::make_unique<ThreadLocalCurlHandle>();
  }
  return *instance_;
}

namespace {

size_t WriteCallback(void *contents, size_t size, size_t nmemb,
                     std::string *response) {
  const size_t total_size = size * nmemb;
  response->append(static_cast<char *>(contents), total_size);
  return total_size;
}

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

using UrlParams = std::vector<std::pair<std::string, std::string>>;

std::string UrlFormat(const std::string &url, const UrlParams &url_params) {
  std::string result = url;
  for (const auto &[key, value] : url_params) {
    const std::string key_str = "{" + key + "}";
    result = result.replace(result.find(key_str), key_str.length(),
                            UrlEncode(value));
  }
  return result;
}

// Docker 的错误响应不保证是 JSON：例如 Docker Desktop 的 mounts denied
// 会返回 text/plain。非 JSON 时退回原文，避免解析失败抛异常导致进程退出。
std::string ExtractDockerErrorMessage(const std::string &response) {
  if (response.empty()) {
    return {};
  }
  try {
    const crow::json::rvalue data = crow::json::load(response);
    if (!data) {
      return response;
    }
    if (data.has("message") &&
        data["message"].t() == crow::json::type::String) {
      return std::string(data["message"].s());
    }
    return response;
  } catch (const std::exception &) {
    return response;
  }
}

constexpr std::string_view kDockerContainerStateCreated = "created";
constexpr std::string_view kDockerContainerStateRestarting = "restarting";
constexpr std::string_view kDockerContainerStateRunning = "running";
constexpr std::string_view kDockerContainerStateRemoving = "removing";
constexpr std::string_view kDockerContainerStatePaused = "paused";
constexpr std::string_view kDockerContainerStateExited = "exited";
constexpr std::string_view kDockerContainerStateDead = "dead";
constexpr std::string_view kDockerHealthHealthy = "healthy";
constexpr std::string_view kDockerHealthUnhealthy = "unhealthy";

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

// State.Health.Status（仅 running 时细分）：healthy/unhealthy → 8/9；
// starting（瞬态）与未知值保持 RUNNING
ContainerState ConvertHealthToContainerState(const std::string &health) {
  if (health == kDockerHealthHealthy) {
    return CONTAINER_STATE_HEALTHY;
  }
  if (health == kDockerHealthUnhealthy) {
    return CONTAINER_STATE_UNHEALTHY;
  }
  return CONTAINER_STATE_RUNNING;
}

}  // namespace

int DockerClient::PerformRequest(const std::string &endpoint,
                                 const std::string &method,
                                 const std::string &post_data,
                                 std::string *response,
                                 const std::string &auth_base64,
                                 int64_t timeout_seconds) {
  std::string response_data;

  auto &curl_handle = ThreadLocalCurlHandle::GetInstance();
  CURL *curl = curl_handle.GetHandle();
  if (curl == nullptr) {
    LOG(ERROR) << "Failed to get CURL handle";
    return 500;
  }

  curl_handle.Reset();

  std::string url;
  if (docker_host_.rfind("unix://", 0) == 0) {
    const std::string socket_path = docker_host_.substr(7);
    curl_easy_setopt(curl, CURLOPT_UNIX_SOCKET_PATH, socket_path.c_str());
    url = kDockerHttpBaseUrl + endpoint;
  } else {
    url = docker_host_ + endpoint;
  }

  curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
  curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, WriteCallback);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response_data);
  if (timeout_seconds > 0) {
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, timeout_seconds);
  }

  if (method == "POST") {
    curl_easy_setopt(curl, CURLOPT_POST, 1L);
    if (!post_data.empty()) {
      curl_easy_setopt(curl, CURLOPT_POSTFIELDS, post_data.c_str());
    } else {
      curl_easy_setopt(curl, CURLOPT_POSTFIELDS, "");
    }
  } else if (method == "DELETE") {
    curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, "DELETE");
  }

  struct curl_slist *headers = nullptr;
  if ((method == "POST" || method == "PUT") && !post_data.empty()) {
    headers = curl_slist_append(headers, "Content-Type: application/json");
  }
  if (!auth_base64.empty()) {
    // 契约约定 auth_base64 已是 base64 编码，直接作为 X-Registry-Auth 值
    headers = curl_slist_append(
        headers, (std::string("X-Registry-Auth: ") + auth_base64).c_str());
  }
  curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);

  const CURLcode res = curl_easy_perform(curl);

  int http_status_code = 500;
  if (res == CURLE_OK) {
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_status_code);
  } else {
    LOG(ERROR) << "Docker request failed: " << curl_easy_strerror(res);
  }

  if (headers != nullptr) {
    curl_slist_free_all(headers);
  }
  if (response != nullptr) {
    *response = response_data;
  }

  LOG(INFO) << method << ' ' << http_status_code << ' ' << endpoint;
  return http_status_code;
}

DockerClient::DockerClient(std::string host) : docker_host_(std::move(host)) {}

DockerClient &DockerClient::GetInstance(std::string host) {
  if (!instance_) {
    const std::lock_guard<std::mutex> lock(instance_mutex_);
    if (!instance_) {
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

void DockerClient::ListContainerState(ContainerListResult &result) {
  std::string response;
  const int http_status_code =
      PerformRequest(kDockerEndpointList, "GET", "", &response);
  result.code = http_status_code;
  const crow::json::rvalue data = crow::json::load(response);
  if (http_status_code == crow::status::OK) {
    for (const auto &item : data) {
      DockerContainerInfo container;
      container.id = item["Id"].s();
      const auto &names = item["Names"];
      if (names.size() > 0) {
        container.name = NormalizeDockerName(std::string(names[0].s()));
      }

      // NOTE 停止容器后短时间内再枚举仍可能是 running，Inspect 没有此问题
      InspectContainerResult state_result;
      InspectContainer(container.name, state_result);
      if (state_result.code == crow::status::OK) {
        container.status = state_result.status;
      } else {
        container.status = ConvertStringToContainerState(item["State"].s());
      }
      result.containers.push_back(std::move(container));
    }
  } else {
    result.message = ExtractDockerErrorMessage(response);
  }
}

void DockerClient::InspectContainer(const std::string &name,
                                    InspectContainerResult &result) {
  const std::string endpoint =
      UrlFormat(kDockerEndpointInspect, {{"name", name}});

  std::string response;
  const int http_status_code = PerformRequest(endpoint, "GET", "", &response);
  result.code = http_status_code;
  const crow::json::rvalue data = crow::json::load(response);
  if (http_status_code == crow::status::OK) {
    result.status = ConvertStringToContainerState(data["State"]["Status"].s());
    // running 细分 healthy/unhealthy：配置了 healthcheck 时按
    // State.Health.Status 映射；无 healthcheck 时 Health 为 null/缺字段，
    // starting（瞬态）与其他未知值保持 RUNNING。crow 开启错误检查时
    // 缺失 key 的 operator[] 抛异常、operator bool 对 JSON null 也返回
    // true，需 has() + t() != Null 判空；解析失败按 RUNNING 处理
    if (result.status == CONTAINER_STATE_RUNNING) {
      try {
        const auto &state = data["State"];
        if (state.has("Health")) {
          const auto &health_json = state["Health"];
          if (health_json.t() != crow::json::type::Null &&
              health_json.has("Status")) {
            result.status =
                ConvertHealthToContainerState(health_json["Status"].s());
          }
        }
      } catch (const std::exception &e) {
        LOG(WARNING) << "Failed to parse docker health status for " << name
                     << ": " << e.what();
      }
    }
  } else {
    result.message = ExtractDockerErrorMessage(response);
  }
}

void DockerClient::InspectContainerConfig(const std::string &name,
                                          ContainerConfigResult &result) {
  const std::string endpoint =
      UrlFormat(kDockerEndpointInspect, {{"name", name}});

  std::string response;
  const int http_status_code = PerformRequest(endpoint, "GET", "", &response);
  result.code = http_status_code;
  if (http_status_code == crow::status::OK) {
    result.config_json = std::move(response);
  } else {
    result.message = ExtractDockerErrorMessage(response);
  }
}

void DockerClient::ContainerStats(const std::string &name,
                                  ContainerStatsResult &result) {
  const std::string endpoint = UrlFormat(kDockerEndpointStats, {{"id", name}});

  std::string response;
  // stats 是 5s 上报周期的旁路数据：单容器上限 5s，挂起容器不能拖垮上报
  const int http_status_code = PerformRequest(endpoint, "GET", "", &response,
                                              /*auth_base64=*/{},
                                              /*timeout_seconds=*/5);
  result.code = http_status_code;
  if (http_status_code != crow::status::OK) {
    return;  // 404/409（列表与 stats 之间容器已停止）等 → 发布 0
  }
  try {
    const crow::json::rvalue data = crow::json::load(response);
    const auto &cpu_stats = data["cpu_stats"];
    const auto &precpu_stats = data["precpu_stats"];

    // 有符号差值：容器在两次采样间重启（precpu > cpu）时返回 0%，
    // 避免 uint64 回绕产生巨大假百分比；首帧差值为 0 同样得 0
    const auto cpu_delta =
        static_cast<int64_t>(cpu_stats["cpu_usage"]["total_usage"].u()) -
        static_cast<int64_t>(precpu_stats["cpu_usage"]["total_usage"].u());
    const auto system_delta =
        static_cast<int64_t>(cpu_stats["system_cpu_usage"].u()) -
        static_cast<int64_t>(precpu_stats["system_cpu_usage"].u());

    uint64_t online_cpus = cpu_stats["online_cpus"].u();
    if (online_cpus == 0) {
      // 兼容旧版 docker：无 online_cpus 时按 percpu_usage 条目数推断
      online_cpus = cpu_stats["cpu_usage"]["percpu_usage"].size();
    }
    // docker CLI 同款公式；多核时百分比可超过 100
    if (cpu_delta > 0 && system_delta > 0 && online_cpus > 0) {
      result.cpu_percent = static_cast<double>(cpu_delta) /
                           static_cast<double>(system_delta) *
                           static_cast<double>(online_cpus) * 100.0;
    }
    // 内存用量按 docker CLI 同款 working set 口径：原始 usage 含 page cache，
    // cgroup v1 减 stats.cache、v2 减 stats.inactive_file（字段不存在则退回
    // 原始 usage，兼容老版本 docker）。v1 的 cache 含 shmem（tmpfs），
    // working set 会轻微低估，推理容器基本不用 tmpfs，可接受
    const uint64_t usage = data["memory_stats"]["usage"].u();
    result.memory_limit_bytes = data["memory_stats"]["limit"].u();
    uint64_t working_set = usage;
    if (data["memory_stats"]["stats"].has("cache")) {
      const uint64_t cache = data["memory_stats"]["stats"]["cache"].u();
      working_set = usage > cache ? usage - cache : 0;
    } else if (data["memory_stats"]["stats"].has("inactive_file")) {
      const uint64_t inactive_file =
          data["memory_stats"]["stats"]["inactive_file"].u();
      working_set = usage > inactive_file ? usage - inactive_file : 0;
    }
    result.memory_used_bytes = working_set;
  } catch (const std::exception &e) {
    // 字段缺失/类型不符（crow 开启错误检查会抛异常）：按无数据处理
    LOG(WARNING) << "Failed to parse docker stats for " << name << ": "
                 << e.what();
  }
}

// 参数顺序固定为容器名/重启策略名，与 docker API update 语义一致
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void DockerClient::UpdateRestartPolicy(const std::string &name,
                                       const std::string &policy,
                                       SimpleContainerResult &result) {
  const std::string endpoint =
      UrlFormat(kDockerEndpointContainerUpdate, {{"id", name}});

  crow::json::wvalue body;
  body["RestartPolicy"]["Name"] = policy;

  std::string response;
  const int http_status_code =
      PerformRequest(endpoint, "POST", body.dump(), &response);
  result.code = http_status_code;
  if (http_status_code != crow::status::OK) {
    result.message = ExtractDockerErrorMessage(response);
  }
}

void DockerClient::StartContainer(const std::string &name,
                                  SimpleContainerResult &result) {
  const std::string endpoint = UrlFormat(kDockerEndpointStart, {{"id", name}});

  std::string response;
  const int http_status_code = PerformRequest(endpoint, "POST", "", &response);
  result.code = http_status_code;
  if (http_status_code != crow::status::NO_CONTENT &&
      http_status_code != crow::status::NOT_MODIFIED) {
    result.message = ExtractDockerErrorMessage(response);
  }
}

void DockerClient::StopContainer(const std::string &name,
                                 SimpleContainerResult &result) {
  const std::string endpoint = UrlFormat(kDockerEndpointStop, {{"id", name}});

  std::string response;
  const int http_status_code = PerformRequest(endpoint, "POST", "", &response);
  result.code = http_status_code;
  if (http_status_code != crow::status::NO_CONTENT &&
      http_status_code != crow::status::NOT_MODIFIED) {
    result.message = ExtractDockerErrorMessage(response);
  }
}

void DockerClient::RestartContainer(const std::string &name,
                                    SimpleContainerResult &result) {
  const std::string endpoint =
      UrlFormat(kDockerEndpointRestart, {{"id", name}});

  std::string response;
  const int http_status_code = PerformRequest(endpoint, "POST", "", &response);
  result.code = http_status_code;
  if (http_status_code != crow::status::NO_CONTENT) {
    result.message = ExtractDockerErrorMessage(response);
  }
}

// 参数语义与 docker API 一致（name/config_json），调用点均按名称传参
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void DockerClient::CreateContainer(const std::string &name,
                                   const std::string &config_json,
                                   CreateContainerResult &result) {
  const std::string endpoint =
      UrlFormat(kDockerEndpointContainerCreate, {{"name", name}});

  std::string response;
  const int http_status_code =
      PerformRequest(endpoint, "POST", config_json, &response);
  result.code = http_status_code;
  if (http_status_code == crow::status::CREATED) {
    const crow::json::rvalue data = crow::json::load(response);
    result.container_id = data["Id"].s();
  } else {
    result.message = ExtractDockerErrorMessage(response);
  }
}

void DockerClient::RemoveContainer(const std::string &name,
                                   SimpleContainerResult &result) {
  const std::string endpoint =
      UrlFormat(kDockerEndpointContainerRemove, {{"id", name}});

  std::string response;
  const int http_status_code =
      PerformRequest(endpoint, "DELETE", "", &response);
  result.code = http_status_code;
  if (http_status_code != crow::status::NO_CONTENT) {
    result.message = ExtractDockerErrorMessage(response);
  }
}

void DockerClient::ListImage(const std::string &prefix_filter,
                             ListImageResult &result) {
  const std::string endpoint = UrlFormat(kDockerEndpointImageList, {});

  std::string response;
  const int http_status_code = PerformRequest(endpoint, "GET", "", &response);
  result.code = http_status_code;
  if (http_status_code == crow::status::OK) {
    const crow::json::rvalue data = crow::json::load(response);
    for (const auto &item : data) {
      const auto tags = item["RepoTags"];
      for (const auto &tag : tags) {
        const std::string tag_str = tag.s();
        if (!prefix_filter.empty() &&
            tag_str.compare(0, prefix_filter.size(), prefix_filter) != 0) {
          continue;
        }
        result.tags.push_back(tag_str);
      }
    }
  }
}

// 参数顺序固定为 image/tag/auth_base64，与 docker pull 语义一致
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void DockerClient::CreateImage(const std::string &image, const std::string &tag,
                               const std::string &auth_base64,
                               CreateImageResult &result) {
  const std::string endpoint = UrlFormat(kDockerEndpointImageCreate,
                                         {{"fromImage", image}, {"tag", tag}});

  // 镜像拉取可能耗时数分钟，单独放宽超时
  const int http_status_code =
      PerformRequest(endpoint, "POST", "", nullptr, auth_base64, 600);
  result.code = http_status_code;
  if (http_status_code != crow::status::OK) {
    result.message = "拉取镜像失败";
  }
}

}  // namespace greenseer
