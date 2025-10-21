#pragma once
#include <curl/curl.h>

#include <iostream>
#include <string>

#include "agent.pb.h"

namespace greenseer {

 const size_t kKB = 1024U; // 单位为KB, 1KB=1,024B
 const size_t kMB = kKB * kKB; // 单位为MB, 1MB=1,024*1,024B

 const std::string kDockerHost = "unix:///var/run/docker.sock";
 const std::string kDockerHostHttp = "http://localhost";

 const std::string kDockerEndpointList = "/containers/json?all=true";
 const std::string kDockerEndpointCreate = "/containers/create?name={name}";
 const std::string kDockerEndpointStart = "/containers/{id}/start";
 const std::string kDockerEndpointStop = "/containers/{id}/stop";
 const std::string kDockerEndpointDelete = "/containers/{id}";

 const std::string kDockerContainerStateCreated = "created";
 const std::string kDockerContainerStateRestarting = "restarting";
 const std::string kDockerContainerStateRunning = "running";
 const std::string kDockerContainerStateRemoving = "removing";
 const std::string kDockerContainerStatePaused = "paused";
 const std::string kDockerContainerStateExited = "exited";
 const std::string kDockerContainerStateDead = "dead";
 const std::string kDockerContainerStateUnspecified = "unspecified";

class DockerClient {
 private:
  CURL *curl_;
  std::string docker_host_;

  int PerformRequest(const std::string &endpoint, const std::string &method,
                     const std::string &post_data, std::string *response);

 public:
  DockerClient(std::string host = kDockerHost);

  ~DockerClient();

  // 获取容器列表
  void ListContainerState(ListContainerStateResult &result);

  // 创建容器
  void CreateContainer(const CreateContainerRequest &container_info,
                       CreateContainerResult &result);

  // 启动容器
  void StartContainer(const StartContainerRequest &container_info,
                      StartContainerResult &result);

  // 停止容器
  void StopContainer(const StopContainerRequest &container_info,
                     StopContainerResult &result);

  // 删除容器
  void DeleteContainer(const DeleteContainerRequest &container_info,
                       DeleteContainerResult &result);
};

}  // namespace greenseer
