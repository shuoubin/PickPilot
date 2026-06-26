#include "model_publish.hpp"

#include <filesystem>
#include <fstream>
#include <string>

#include "absl/flags/flag.h"
#include "absl/log/log.h"
#include "crow/common.h"
#include "flags.hpp"

namespace fs = std::filesystem;

namespace {

bool IsSafeFilename(const std::string& name) {
  if (name.empty()) {
    return false;
  }
  if (name.find('/') != std::string::npos ||
      name.find('\\') != std::string::npos) {
    return false;
  }
  if (name == "." || name == "..") {
    return false;
  }
  return true;
}

bool IsSubpathOf(const fs::path& root, const fs::path& candidate) {
  std::error_code path_err;
  fs::path canonical_root = fs::weakly_canonical(root, path_err);
  if (path_err) {
    canonical_root = fs::absolute(root);
  }
  fs::path canonical_candidate = fs::weakly_canonical(candidate, path_err);
  if (path_err) {
    canonical_candidate = fs::absolute(candidate);
  }
  const auto root_str = canonical_root.lexically_normal().string();
  const auto candidate_str = canonical_candidate.lexically_normal().string();
  if (candidate_str.size() < root_str.size()) {
    return false;
  }
  return candidate_str.compare(0, root_str.size(), root_str) == 0 &&
         (candidate_str.size() == root_str.size() ||
          candidate_str[root_str.size()] == '/' ||
          candidate_str[root_str.size()] == fs::path::preferred_separator);
}

}  // namespace

namespace greenseer {

std::optional<ClientMessage> ModelPublishContext::ReceiveMeta(
    ModelPublishMeta& meta) {
  meta_ = std::move(meta);
  const std::string& filename_only = meta_.filename();
  if (!IsSafeFilename(filename_only)) {
    ClientMessage reply;
    auto& result = *reply.mutable_publish_model();
    result.set_code(crow::status::BAD_REQUEST);
    result.set_message("invalid filename");
    return reply;
  }
  const fs::path root(absl::GetFlag(FLAGS_necessi_models_path));
  std::error_code mkdir_err;
  fs::create_directories(root, mkdir_err);
  if (mkdir_err) {
    ClientMessage reply;
    auto& result = *reply.mutable_publish_model();
    result.set_code(crow::status::INTERNAL_SERVER_ERROR);
    result.set_message(std::string("create_directories: ") +
                       mkdir_err.message());
    return reply;
  }

  const fs::path full = (root / fs::path(filename_only)).lexically_normal();
  if (!IsSubpathOf(root, full)) {
    ClientMessage reply;
    auto& result = *reply.mutable_publish_model();
    result.set_code(crow::status::BAD_REQUEST);
    result.set_message("path escapes models root");
    return reply;
  }

  full_path_ = full.string();
  LOG(INFO) << "Full path: " << full_path_;
  out_.open(full_path_, std::ios::binary | std::ios::trunc);
  if (!out_) {
    ClientMessage reply;
    auto& result = *reply.mutable_publish_model();
    result.set_code(crow::status::INTERNAL_SERVER_ERROR);
    result.set_message("open file for write failed");
    return reply;
  }
  LOG(INFO) << "Receive Meta";
  return std::nullopt;
}

std::optional<ClientMessage> ModelPublishContext::ReceiveChunk(
    ModelPublishChunk& chunk) {
  const std::string& data = chunk.data();
  if (data.empty()) {
    ClientMessage reply;
    auto& result = *reply.mutable_publish_model();
    result.set_code(crow::status::BAD_REQUEST);
    result.set_message("empty chunk");
    Revert();
    return reply;
  }
  out_.write(data.data(), static_cast<std::streamsize>(data.size()));
  if (!out_) {
    ClientMessage reply;
    auto& result = *reply.mutable_publish_model();
    result.set_code(crow::status::INTERNAL_SERVER_ERROR);
    result.set_message("write failed");
    Revert();
    return reply;
  }
  bytes_written_ += static_cast<uint64_t>(data.size());

  return std::nullopt;
}

ClientMessage ModelPublishContext::ReceiveEnd(ModelPublishEnd& msg) {
  ClientMessage reply;
  auto& result = *reply.mutable_publish_model();
  if (msg.error()) {
    Revert();
  } else {
    if (bytes_written_ == 0) {
      Revert();
      result.set_code(crow::status::BAD_REQUEST);
      result.set_message("no model data received");
      return reply;
    }
  }
  result.set_code(crow::status::OK);
  return reply;
}

void ModelPublishContext::Revert() {
  if (!full_path_.empty()) {
    std::error_code remove_err;
    fs::remove(full_path_, remove_err);
  }
}

std::optional<ClientMessage> ModelPublishContext::ReceiveMeta(
    PendingManager<ServerMessage>& pending, ServerMessage& msg) {
  const auto ctx = pending.CreateContext<ModelPublishContext>(msg.id());
  auto reply = ctx->ReceiveMeta(*msg.mutable_publish_model_meta());
  if (reply) {
    reply->set_id(msg.id());
    pending.RemoveContext(msg.id());
  }
  return reply;
}

std::optional<ClientMessage> ModelPublishContext::ReceiveChunk(
    PendingManager<ServerMessage>& pending, ServerMessage& msg) {
  const auto ctx = pending.GetContextAndTouch<ModelPublishContext>(msg.id());
  if (!ctx) {
    ClientMessage reply;
    reply.set_id(msg.id());
    reply.mutable_publish_model()->set_code(crow::status::BAD_REQUEST);
    reply.mutable_publish_model()->set_message("bad message order");
    return reply;
  }
  auto reply = ctx->ReceiveChunk(*msg.mutable_publish_model_chunk());
  if (reply) {
    reply->set_id(msg.id());
    pending.RemoveContext(msg.id());
  }
  return reply;
}

ClientMessage ModelPublishContext::ReceiveEnd(
    PendingManager<ServerMessage>& pending, ServerMessage& msg) {
  const auto ctx = pending.GetContextAndTouch<ModelPublishContext>(msg.id());
  if (!ctx) {
    ClientMessage reply;
    reply.set_id(msg.id());
    reply.mutable_publish_model()->set_code(crow::status::BAD_REQUEST);
    reply.mutable_publish_model()->set_message("bad message order");
    return reply;
  }
  auto reply = ctx->ReceiveEnd(*msg.mutable_publish_model_end());
  reply.set_id(msg.id());
  pending.RemoveContext(msg.id());
  return reply;
}

}  // namespace greenseer
