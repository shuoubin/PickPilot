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
  static constexpr std::string_view kPattern = "/tmp/greenseer_publish_XXXXXX";
  std::string pattern(kPattern);
  const int file_desc = mkstemp(pattern.data());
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
    std::filesystem::remove(pattern.c_str());
    return false;
  }
  *out_path = std::move(pattern);
  return true;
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

crow::response Server::PublishModelMultipartHandler(const crow::request &req,
                                                    const AuthContext &auth) {
  PublishModelAgentsResponse response;

  crow::multipart::message msg(req);

  crow::multipart::part const file_part = msg.get_part_by_name("file");

  std::string const upload_name = FilenameFromPart(file_part);
  std::string temp_path;
  if (!WriteBodyToTempFile(file_part.body, &temp_path)) {
    LOG(ERROR) << "Write upload temp file failed";
    return ResponseMessage(response, crow::status::INTERNAL_SERVER_ERROR);
  }
  const TempFileRemove tmp_rm{std::filesystem::path(temp_path)};

  GetServerResponse servers_snapshot;
  if (!mongodb_helper_->ListServers(servers_snapshot, SiteFilterFor(auth))) {
    LOG(ERROR) << "ListServers failed (model publish)";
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
    const auto connection = tunnel_registry_->GetByIp(srv_ptr->ip());
    if (!connection) {
      AppendPublishServerResult(&response, srv_ptr->id(), false, "agent未连接");
      continue;
    }

    ModelPublishResult const agent_result =
        connection->PublishModel(temp_path, {}, upload_name);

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
        const auto auth = ParseAuthContext(req);
        if (!auth.has_value()) {
          return crow::response(crow::status::UNAUTHORIZED);
        }
        if (!EnsureWriteAccess(*auth)) {
          return crow::response(crow::status::FORBIDDEN);
        }
        try {
          return PublishModelMultipartHandler(req, *auth);
        } catch (...) {
          const PublishModelAgentsResponse empty_response{};
          return ResponseMessage(empty_response, crow::status::BAD_REQUEST);
        }
      });
}

}  // namespace greenseer
