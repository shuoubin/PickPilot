#include <absl/log/log.h>
#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "absl/strings/str_cat.h"
#include "crow/multipart.h"
#include "server.hpp"

namespace greenseer {

namespace {

void AppendPublishServerResult(PublishModelAgentsResponse *response,
                               std::string server_id, bool succeeded,
                               std::string detail_message) {
  PublishModelAgentResult *target = response->add_results();
  target->set_server_id(std::move(server_id));
  target->set_ok(succeeded);
  target->set_message(std::move(detail_message));
}

std::string FilenameFromPart(const crow::multipart::part &part) {
  auto const disposition_it = part.headers.find("Content-Disposition");
  if (disposition_it != part.headers.end()) {
    const crow::multipart::header &disposition = disposition_it->second;
    auto filename_param = disposition.params.find("filename");
    if (filename_param != disposition.params.end()) {
      std::string basename = filename_param->second;
      if (basename.size() >= 2 && basename.front() == '"' &&
          basename.back() == '"') {
        basename = basename.substr(1, basename.size() - 2);
      }
      if (!basename.empty()) {
        return basename;
      }
    }
  }
  return "model.bin";
}

bool WriteBodyToTempFile(const std::string &body_data, std::string *out_path) {
  static constexpr std::string_view k_pattern = "/tmp/greenseer_publish_XXXXXX";
  std::vector<char> pattern_buf(std::begin(k_pattern), std::end(k_pattern));
  const int file_desc = mkstemp(pattern_buf.data());
  if (file_desc < 0) {
    return false;
  }
  bool write_ok = body_data.empty();
  if (!body_data.empty()) {
    ssize_t const written =
        ::write(file_desc, body_data.data(), body_data.size());
    write_ok = (written == static_cast<ssize_t>(body_data.size()));
  }
  ::close(file_desc);
  if (!write_ok) {
    std::filesystem::remove(pattern_buf.data());
    return false;
  }
  *out_path = pattern_buf.data();
  return true;
}

struct ModelPublishStreamInput {
  std::string absolute_file_path;
  std::string basename;
};

ModelPublishResult DispatchModelToServer(Agent::Stub *stub,
                                         const ModelPublishStreamInput &input) {
  grpc::ClientContext ctx;
  ctx.set_deadline(std::chrono::system_clock::now() +
                   std::chrono::seconds(kGrpcPublishModelTimeoutSeconds));

  ModelPublishResult publish_result{};
  std::unique_ptr<grpc::ClientWriterInterface<ModelPublishChunk>> writer =
      stub->PublishModel(&ctx, &publish_result);

  ModelPublishChunk meta_only{};
  meta_only.mutable_meta()->set_filename(input.basename);
  if (!writer->Write(meta_only)) {
    publish_result.Clear();
    publish_result.set_code(
        static_cast<int32_t>(crow::status::INTERNAL_SERVER_ERROR));
    publish_result.set_message("写入首包(meta)失败");
    return publish_result;
  }

  std::ifstream input_stream(input.absolute_file_path, std::ios::binary);
  if (!input_stream) {
    ctx.TryCancel();
    publish_result.Clear();
    publish_result.set_code(
        static_cast<int32_t>(crow::status::INTERNAL_SERVER_ERROR));
    publish_result.set_message("读取临时模型文件失败");
    return publish_result;
  }

  constexpr auto k_read_chunk_bytes = static_cast<std::streamsize>(256 * 1024);
  const auto chunk_capacity = static_cast<size_t>(k_read_chunk_bytes);
  std::vector<char> buf(chunk_capacity);
  while (true) {
    input_stream.read(buf.data(), k_read_chunk_bytes);
    auto const chunk_gcount = input_stream.gcount();
    if (chunk_gcount <= 0) {
      break;
    }
    ModelPublishChunk chunk{};
    chunk.set_data(buf.data(), static_cast<size_t>(chunk_gcount));
    if (!writer->Write(chunk)) {
      ctx.TryCancel();
      publish_result.Clear();
      publish_result.set_code(static_cast<int32_t>(crow::status::BAD_GATEWAY));
      publish_result.set_message("写入模型分片失败");
      return publish_result;
    }
  }

  if (!writer->WritesDone()) {
    publish_result.Clear();
    publish_result.set_code(static_cast<int32_t>(crow::status::BAD_GATEWAY));
    publish_result.set_message("结束发送流失败");
    return publish_result;
  }

  grpc::Status const finish_status = writer->Finish();
  if (!finish_status.ok()) {
    publish_result.Clear();
    publish_result.set_code(static_cast<int32_t>(crow::status::BAD_GATEWAY));
    publish_result.set_message(
        absl::StrCat("gRPC: ", finish_status.error_message()));
    return publish_result;
  }
  return publish_result;
}

class TempFileRemove final {
 public:
  explicit TempFileRemove(std::filesystem::path path)
      : path_(std::move(path)) {}
  ~TempFileRemove() {
    std::error_code remove_err{};
    std::filesystem::remove(path_, remove_err);
  }
  TempFileRemove(const TempFileRemove &) = delete;
  TempFileRemove &operator=(const TempFileRemove &) = delete;
  TempFileRemove(TempFileRemove &&) noexcept = default;
  TempFileRemove &operator=(TempFileRemove &&) noexcept = default;

 private:
  std::filesystem::path path_;
};

}  // namespace

crow::response Server::PublishModelMultipartHandler(const crow::request &req) {
  PublishModelAgentsResponse response;

  crow::multipart::message msg(req);

  crow::multipart::part const file_part = msg.get_part_by_name("file");

  std::string const upload_name = FilenameFromPart(file_part);
  std::string temp_path;
  if (!WriteBodyToTempFile(file_part.body, &temp_path)) {
    LOG(ERROR) << "写入上传临时文件失败";
    return ResponseMessage(response, crow::status::INTERNAL_SERVER_ERROR);
  }
  const TempFileRemove tmp_rm{std::filesystem::path(temp_path)};

  GetServerResponse servers_snapshot;
  if (!mongodb_helper_->ListServers(servers_snapshot)) {
    LOG(ERROR) << "ListServers 失败（模型分发）";
    return ResponseMessage(response, crow::status::INTERNAL_SERVER_ERROR);
  }

  std::vector<const ServerInfo *> sorted;
  sorted.reserve(static_cast<size_t>(servers_snapshot.servers_size()));
  for (const auto &server : servers_snapshot.servers()) {
    sorted.push_back(&server);
  }
  std::sort(sorted.begin(), sorted.end(),
            [](const ServerInfo *lhs, const ServerInfo *rhs) {
              return lhs->id() < rhs->id();
            });

  for (const ServerInfo *srv_ptr : sorted) {
    std::shared_ptr<Agent::Stub> const stub_shared =
        agent_node_manager_->GetOnlineAgentStubOrNull(
            srv_ptr->id(), srv_ptr->ip(), srv_ptr->port());
    if (!stub_shared) {
      AppendPublishServerResult(&response, srv_ptr->id(), false,
                                "代理节点离线");
      continue;
    }

    ModelPublishResult const agent_result = DispatchModelToServer(
        stub_shared.get(), ModelPublishStreamInput{temp_path, upload_name});

    bool const ok_rpc = agent_result.code() == crow::status::OK;
    AppendPublishServerResult(
        &response, srv_ptr->id(), ok_rpc,
        agent_result.message().empty()
            ? std::string(
                  ok_rpc ? "ok"
                         : absl::StrCat("agent code=", agent_result.code()))
            : agent_result.message());
  }

  return ResponseMessage(response, crow::status::OK);
}

void Server::RegisterModelAPI() {
  CROW_ROUTE((*app_), "/api/model/publish")
      .methods("POST"_method)([this](const crow::request &req) {
        try {
          return PublishModelMultipartHandler(req);
        } catch (...) {
          const PublishModelAgentsResponse empty_response{};
          return ResponseMessage(empty_response, crow::status::BAD_REQUEST);
        }
      });
}

}  // namespace greenseer
