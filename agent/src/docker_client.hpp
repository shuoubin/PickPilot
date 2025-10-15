#pragma once
#include <curl/curl.h>

#include <iostream>
#include <string>

#include "agent.pb.h"

namespace greenseer {

class DockerClient {
 private:
  CURL *curl_;
  std::string docker_host_;

  int PerformRequest(const std::string &endpoint, const std::string &method,
                     const std::string &postData, std::string *response);

 public:
  DockerClient(std::string host = "unix:///var/run/docker.sock");

  ~DockerClient();

  // 获取容器列表
  void ListContainerState(ListContainerStateResult &result);

  // 创建容器
  void CreateContainer(const CreateContainerRequest &containerInfo,
                       CreateContainerResult &result);

  // 启动容器
  void StartContainer(const StartContainerRequest &containerInfo,
                      StartContainerResult &result);

  // 停止容器
  void StopContainer(const StopContainerRequest &containerInfo,
                     StopContainerResult &result);

  // 删除容器
  void DeleteContainer(const DeleteContainerRequest &containerInfo,
                       DeleteContainerResult &result);
};

}  // namespace greenseer
