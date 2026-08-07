#pragma once

#include "agent.grpc.pb.h"

namespace greenseer {

enum class TunnelMessageKind {
  ClientCallServer,
  ServerCallClient,
  ClientReplyServer,
  ServerReplyClient,
};

inline constexpr TunnelMessageKind ClassifyTunnelMessage(
    ClientMessage::PayloadCase payload_case) {
  switch (payload_case) {
    case ClientMessage::kHealthCheck:
    case ClientMessage::kResourceReport:
    case ClientMessage::kContainerReport:
    case ClientMessage::kRegister:
    case ClientMessage::PAYLOAD_NOT_SET:
      return TunnelMessageKind::ClientCallServer;
    default:
      return TunnelMessageKind::ClientReplyServer;
  }
}

inline constexpr TunnelMessageKind ClassifyTunnelMessage(
    ServerMessage::PayloadCase payload_case) {
  switch (payload_case) {
    case ServerMessage::kHealthCheck:
    case ServerMessage::kResourceReport:
    case ServerMessage::kContainerReport:
    case ServerMessage::PAYLOAD_NOT_SET:
      return TunnelMessageKind::ServerReplyClient;
    default:
      return TunnelMessageKind::ServerCallClient;
  }
}

}  // namespace greenseer
