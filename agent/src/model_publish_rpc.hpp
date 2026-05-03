#pragma once

#include <grpcpp/support/server_callback.h>

#include "agent.grpc.pb.h"

namespace greenseer {

// 创建客户端流式 PublishModel 的 ServerReadReactor（由调用方管理生命周期）。
grpc::ServerReadReactor<ModelPublishChunk> *NewModelPublishReactor(
    ModelPublishResult *response);

}  // namespace greenseer
