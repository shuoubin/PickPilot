#pragma once

#include "agent.grpc.pb.h"

namespace greenseer {

enum class TunnelMessageKind { Push, RpcReply };

inline bool IsRpcReply(TunnelMessageKind kind) {
  return kind == TunnelMessageKind::RpcReply;
}

inline TunnelMessageKind ClassifyClientMessage(
    ClientMessage::PayloadCase payload_case) {
  switch (payload_case) {
    case ClientMessage::kHealthCheck:
    case ClientMessage::kResourceReport:
    case ClientMessage::kContainerReport:
    case ClientMessage::kRegister:
    case ClientMessage::PAYLOAD_NOT_SET:
      return TunnelMessageKind::Push;
    default:
      return TunnelMessageKind::RpcReply;
  }
}

inline TunnelMessageKind ClassifyServerMessage(
    ServerMessage::PayloadCase payload_case) {
  switch (payload_case) {
    case ServerMessage::kHealthCheck:
    case ServerMessage::kResourceReport:
    case ServerMessage::kContainerReport:
    case ServerMessage::PAYLOAD_NOT_SET:
      return TunnelMessageKind::Push;
    default:
      return TunnelMessageKind::RpcReply;
  }
}

inline bool IsClientRpcReply(const ClientMessage &msg) {
  return IsRpcReply(ClassifyClientMessage(msg.payload_case()));
}

inline bool IsServerInitiatedRequest(const ServerMessage &msg) {
  // Server→agent: Push = ack to agent heartbeat/report; RpcReply = command RPC.
  return IsRpcReply(ClassifyServerMessage(msg.payload_case()));
}

}  // namespace greenseer
