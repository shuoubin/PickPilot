#pragma once

namespace greenseer {

const std::string kDockerHost = "unix:///var/run/docker.sock";
// unix socket 请求的 HTTP URL 前缀（host 无实际意义）
const std::string kDockerHttpBaseUrl = "http://localhost";

const std::string kDockerEndpointList = "/containers/json?all=true";
const std::string kDockerEndpointInspect = "/containers/{name}/json";
const std::string kDockerEndpointStart = "/containers/{id}/start";
const std::string kDockerEndpointStop = "/containers/{id}/stop?t=15";
const std::string kDockerEndpointRestart = "/containers/{id}/restart?t=15";
const std::string kDockerEndpointContainerUpdate = "/containers/{id}/update";
// stream=false：单次返回一个 JSON 对象（CPU 差值 + 内存用量），
// 兼容现有缓冲式响应读取，无需流式解析
const std::string kDockerEndpointStats = "/containers/{id}/stats?stream=false";

const std::string kDockerEndpointContainerCreate =
    "/containers/create?name={name}";
const std::string kDockerEndpointContainerRemove = "/containers/{id}";

const std::string kDockerEndpointImageList = "/images/json";
const std::string kDockerEndpointImageCreate =
    "/images/create?fromImage={fromImage}&tag={tag}";

// 追加值放在 UNSPECIFIED 之后，保持既有值 0-7 数值稳定（下游按 int32
// 透传的契约注释/前端映射依赖这些数值）
enum ContainerState {
  CONTAINER_STATE_CREATED,
  CONTAINER_STATE_RESTARTING,
  CONTAINER_STATE_RUNNING,
  CONTAINER_STATE_REMOVING,
  CONTAINER_STATE_PAUSED,
  CONTAINER_STATE_EXITED,
  CONTAINER_STATE_DEAD,
  CONTAINER_STATE_UNSPECIFIED,
  // running 且配置了 healthcheck 时的细分：健康检查通过/失败
  CONTAINER_STATE_HEALTHY,    // 8
  CONTAINER_STATE_UNHEALTHY,  // 9
};

struct DockerContainerInfo {
  std::string id;
  std::string name;
  ContainerState status = CONTAINER_STATE_UNSPECIFIED;
};

struct ContainerListResult {
  int code = 500;
  std::string message;
  std::vector<DockerContainerInfo> containers;
};

struct InspectContainerResult {
  int code = 500;
  std::string message;
  ContainerState status = CONTAINER_STATE_UNSPECIFIED;
};

struct ContainerStatsResult {
  int code = 500;
  std::string message;
  double cpu_percent = 0.0;
  uint64_t memory_used_bytes = 0;
  uint64_t memory_limit_bytes = 0;
};

struct ContainerConfigResult {
  int code = 500;
  std::string message;
  std::string config_json;
};

struct SimpleContainerResult {
  int code = 500;
  std::string message;
};

struct ListImageResult {
  int code = 500;
  std::vector<std::string> tags;
};

struct CreateImageResult {
  int code = 500;
  std::string message;
};

struct CreateContainerResult {
  int code = 500;
  std::string message;
  std::string container_id;
};

inline bool IsHttpSucceeded(int code) { return code / 100 == 2; }

// 线程本地 CURL 句柄（连接复用）
class ThreadLocalCurlHandle {
 public:
  ThreadLocalCurlHandle();
  ~ThreadLocalCurlHandle();

  CURL *GetHandle() { return curl_; }
  void Reset();

  ThreadLocalCurlHandle(const ThreadLocalCurlHandle &) = delete;
  ThreadLocalCurlHandle &operator=(const ThreadLocalCurlHandle &) = delete;

  static ThreadLocalCurlHandle &GetInstance();

 private:
  CURL *curl_;
  static thread_local std::unique_ptr<ThreadLocalCurlHandle> instance_;
};

// Docker API 客户端（unix socket）；单例
class DockerClient {
 public:
  static DockerClient &GetInstance(std::string host = kDockerHost);

  void ListContainerState(ContainerListResult &result);
  void InspectContainer(const std::string &name,
                        InspectContainerResult &result);
  // 返回 inspect 原始 JSON（克隆容器配置用）
  void InspectContainerConfig(const std::string &name,
                              ContainerConfigResult &result);
  // 一次性容器资源统计（stream=false 返回单 JSON 对象）；
  // 解析失败/容器非运行态保持 0，调用方按 code 判断 HTTP 成败
  void ContainerStats(const std::string &name, ContainerStatsResult &result);
  void UpdateRestartPolicy(const std::string &name, const std::string &policy,
                           SimpleContainerResult &result);
  void StartContainer(const std::string &name, SimpleContainerResult &result);
  void StopContainer(const std::string &name, SimpleContainerResult &result);
  void RestartContainer(const std::string &name, SimpleContainerResult &result);
  // config_json 为 docker create 请求体（见 container_request_builder）
  void CreateContainer(const std::string &name, const std::string &config_json,
                       CreateContainerResult &result);
  void RemoveContainer(const std::string &name, SimpleContainerResult &result);

  void ListImage(const std::string &prefix_filter, ListImageResult &result);
  // auth_base64 已是 base64 后的 docker 认证 json，直接放入 X-Registry-Auth
  void CreateImage(const std::string &image, const std::string &tag,
                   const std::string &auth_base64, CreateImageResult &result);

 private:
  explicit DockerClient(std::string host);
  int PerformRequest(const std::string &endpoint, const std::string &method,
                     const std::string &post_data, std::string *response,
                     const std::string &auth_base64 = {},
                     int64_t timeout_seconds = 30);

  std::string docker_host_;
  static std::mutex instance_mutex_;
  static std::unique_ptr<DockerClient> instance_;
};

}  // namespace greenseer
