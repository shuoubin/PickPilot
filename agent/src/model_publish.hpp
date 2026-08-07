#pragma once

#include <fstream>

#include "agent.grpc.pb.h"
#include "pending_manager.hpp"

namespace greenseer {

class ModelPublishContext : public PendingContext {
 private:
  ModelPublishMeta meta_{};
  std::ofstream out_{};
  uint64_t bytes_written_{};
  std::string full_path_{};

  std::optional<ClientMessage> ReceiveMeta(ModelPublishMeta &meta);
  std::optional<ClientMessage> ReceiveChunk(ModelPublishChunk &chunk);
  ClientMessage ReceiveEnd(ModelPublishEnd &msg);

  void Revert();

 public:
  static std::optional<ClientMessage> ReceiveMeta(
      PendingManager<ServerMessage> &pending, ServerMessage &msg);
  static std::optional<ClientMessage> ReceiveChunk(
      PendingManager<ServerMessage> &pending, ServerMessage &msg);
  static ClientMessage ReceiveEnd(PendingManager<ServerMessage> &pending,
                                  ServerMessage &msg);
};

}  // namespace greenseer
