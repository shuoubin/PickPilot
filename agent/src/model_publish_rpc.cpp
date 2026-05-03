#include "model_publish_rpc.hpp"

#include <grpcpp/support/server_callback.h>

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>

#include "crow/common.h"
#include "grpcpp/grpcpp.h"

namespace fs = std::filesystem;

using grpc::ServerReadReactor;
using grpc::Status;

namespace {

fs::path ModelsRootFromEnv() {
  const char *env_ptr = std::getenv("NECESSI_MODELS_PATH");
  if (env_ptr != nullptr && std::strlen(env_ptr) != 0U) {
    return fs::path(env_ptr);
  }
  return fs::path("/data/necessi/models");
}

bool IsSafeFilename(const std::string &name) {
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

bool IsSubpathOf(const fs::path &root, const fs::path &candidate) {
  std::error_code path_err;
  fs::path canonical_root = fs::weakly_canonical(root, path_err);
  if (path_err) {
    canonical_root = fs::absolute(root);
  }
  fs::path canonical_candidate = fs::weakly_canonical(candidate, path_err);
  if (path_err) {
    canonical_candidate = fs::absolute(candidate);
  }
  auto root_str = canonical_root.lexically_normal().string();
  auto candidate_str = canonical_candidate.lexically_normal().string();
  if (candidate_str.size() < root_str.size()) {
    return false;
  }
  return candidate_str.compare(0, root_str.size(), root_str) == 0 &&
         (candidate_str.size() == root_str.size() ||
          candidate_str[root_str.size()] == '/' ||
          candidate_str[root_str.size()] == fs::path::preferred_separator);
}

class ModelPublishRpcReactor final
    : public grpc::ServerReadReactor<greenseer::ModelPublishChunk> {
 public:
  explicit ModelPublishRpcReactor(greenseer::ModelPublishResult *response)
      : response_(response) {
    StartRead(&chunk_);
  }

  void OnReadDone(bool read_ok) override {
    if (!read_ok) {
      FinishWithOutcome();
      return;
    }

    if (chunk_.has_meta()) {
      if (meta_applied_) {
        fail_message_ = "duplicate meta in stream";
        FinishWithOutcome();
        return;
      }
      const greenseer::ModelPublishMeta &meta = chunk_.meta();
      const std::string &filename_only = meta.filename();
      if (!IsSafeFilename(filename_only)) {
        fail_message_ = "invalid filename";
        FinishWithOutcome();
        return;
      }
      const fs::path root = ModelsRootFromEnv();
      std::error_code mkdir_err;
      fs::create_directories(root, mkdir_err);
      if (mkdir_err) {
        fail_message_ =
            std::string("create_directories: ") + mkdir_err.message();
        FinishWithOutcome();
        return;
      }

      const fs::path full = (root / fs::path(filename_only)).lexically_normal();
      if (!IsSubpathOf(root, full)) {
        fail_message_ = "path escapes models root";
        FinishWithOutcome();
        return;
      }

      out_.open(full.string(), std::ios::binary | std::ios::trunc);
      if (!out_) {
        fail_message_ = "open file for write failed";
        FinishWithOutcome();
        return;
      }
      meta_applied_ = true;
    } else if (!meta_applied_) {
      fail_message_ = "first chunk must carry meta.filename";
      FinishWithOutcome();
      return;
    }

    const std::string &data = chunk_.data();
    if (!data.empty()) {
      out_.write(data.data(), static_cast<std::streamsize>(data.size()));
      if (!out_) {
        fail_message_ = "write failed";
        FinishWithOutcome();
        return;
      }
      bytes_written_ += static_cast<uint64_t>(data.size());
    }

    chunk_.Clear();
    StartRead(&chunk_);
  }

  void OnDone() override { delete this; }

  void OnCancel() override {
    if (out_.is_open()) {
      out_.close();
    }
    cancelled_ = true;
  }

 private:
  void FinishWithOutcome() {
    if (out_.is_open()) {
      out_.close();
    }
    if (cancelled_) {
      response_->set_code(
          static_cast<int32_t>(crow::status::SERVICE_UNAVAILABLE));
      response_->set_message("cancelled");
      Finish(Status::OK);
      return;
    }
    if (!fail_message_.empty()) {
      response_->set_code(static_cast<int32_t>(crow::status::BAD_REQUEST));
      response_->set_message(fail_message_);
      Finish(Status::OK);
      return;
    }
    if (!meta_applied_ || bytes_written_ == 0) {
      response_->set_code(static_cast<int32_t>(crow::status::BAD_REQUEST));
      response_->set_message("no model data received");
      Finish(Status::OK);
      return;
    }
    response_->set_code(static_cast<int32_t>(crow::status::OK));
    response_->set_message("ok");
    Finish(Status::OK);
  }

  greenseer::ModelPublishChunk chunk_{};
  greenseer::ModelPublishResult *response_ = nullptr;
  std::ofstream out_{};
  uint64_t bytes_written_ = 0;
  bool meta_applied_ = false;
  bool cancelled_ = false;
  std::string fail_message_{};
};

}  // namespace

namespace greenseer {

grpc::ServerReadReactor<ModelPublishChunk> *NewModelPublishReactor(
    ModelPublishResult *response) {
  return new ModelPublishRpcReactor(response);
}

}  // namespace greenseer
