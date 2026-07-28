#pragma once
#include <curl/curl.h>

#include <iostream>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "agent.pb.h"

namespace greenseer {

const int64_t kKB = 1024LL;     // 单位为KB, 1KB=1,024B
const int64_t kMB = kKB * kKB;  // 单位为MB, 1MB=1,024*1,024B

const std::string kDockerHost = "unix:///var/run/docker.sock";
const std::string kDockerHostHttp = "http://localhost";

const std::string kDockerEndpointList = "/containers/json?all=true";
const std::string kDockerEndpointInspect = "/containers/{name}/json";
const std::string kDockerEndpointCreate = "/containers/create?name={name}";
const std::string kDockerEndpointStart = "/containers/{id}/start";
const std::string kDockerEndpointStop = "/containers/{id}/stop?t=15";
const std::string kDockerEndpointRestart = "/containers/{id}/restart?t=15";
const std::string kDockerEndpointDelete = "/containers/{id}";

const std::string kDockerEndpointImageList = "/images/json";
const std::string kDockerEndpointImageCreate =
    "/images/create?fromImage={fromImage}&tag={tag}";

const std::string kDockerContainerStateCreated = "created";
const std::string kDockerContainerStateRestarting = "restarting";
const std::string kDockerContainerStateRunning = "running";
const std::string kDockerContainerStateRemoving = "removing";
const std::string kDockerContainerStatePaused = "paused";
const std::string kDockerContainerStateExited = "exited";
const std::string kDockerContainerStateDead = "dead";
const std::string kDockerContainerStateUnspecified = "unspecified";

// 线程本地CURL句柄管理器
class ThreadLocalCurlHandle {
 public:
  ThreadLocalCurlHandle();
  ~ThreadLocalCurlHandle();

  CURL *GetHandle() { return curl_; }
  void Reset();

  // 禁用拷贝构造和赋值（虽然实际使用中不会发生）
  ThreadLocalCurlHandle(const ThreadLocalCurlHandle &) = delete;
  ThreadLocalCurlHandle &operator=(const ThreadLocalCurlHandle &) = delete;

 private:
  CURL *curl_;
  static thread_local std::unique_ptr<ThreadLocalCurlHandle> instance_;

 public:
  static ThreadLocalCurlHandle &GetInstance();
};

inline bool IsHttpSucceeded(int code) { return code / 100 == 2; }

class DockerClient {
 private:
  std::string docker_host_;
  static std::mutex instance_mutex_;
  static std::unique_ptr<DockerClient> instance_;

  // 私有构造，单例模式
  DockerClient(std::string host = kDockerHost);

  DockerClient(const DockerClient &) = delete;
  DockerClient &operator=(const DockerClient &) = delete;

  int PerformRequest(const std::string &endpoint, const std::string &method,
                     const std::string &post_data, std::string *response,
                     const std::string &auth = {});

 public:
  ~DockerClient() = default;

  static DockerClient &GetInstance(std::string host = kDockerHost);

  void ListContainerState(ListContainerStateResult &result);
  void InspectContainer(const std::string &name,
                        InspectContainerStateResult &result);
  void CreateContainer(const CreateContainerRequest &container_info,
                       CreateContainerResult &result);
  void StartContainer(const StartContainerRequest &container_info,
                      StartContainerResult &result);
  void StopContainer(const StopContainerRequest &container_info,
                     StopContainerResult &result);
  void RestartContainer(const RestartContainerRequest &container_info,
                        RestartContainerResult &result);
  void DeleteContainer(const DeleteContainerRequest &container_info,
                       DeleteContainerResult &result);

  void ListImage(const ListDockerImageRequest &req,
                 ListDockerImageResult &result);
  void CreateImage(const CreateDockerImageRequest &req,
                   CreateDockerImageResult &result);
};

}  // namespace greenseer
