#include "registry_client.hpp"

#include <absl/flags/declare.h>
#include <absl/flags/flag.h>
#include <absl/log/log.h>
#include <curl/curl.h>
#include <curl/easy.h>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "bsoncxx/builder/basic/document.hpp"
#include "bsoncxx/document/value-fwd.hpp"
#include "bsoncxx/json.hpp"
#include "validation/version_util.hpp"

ABSL_DECLARE_FLAG(std::string, necessi_jihu_username);
ABSL_DECLARE_FLAG(std::string, necessi_jihu_password);
ABSL_DECLARE_FLAG(std::string, greenseer_jihu_username);
ABSL_DECLARE_FLAG(std::string, greenseer_jihu_password);

namespace greenseer {

namespace {

constexpr std::string_view kNecessiJihuRegistry = "registry.jihulab.com";
constexpr std::string_view kUrlJihuAuthPrefix =
    "https://jihulab.com/jwt/auth?service=container_registry&scope=repository:";
constexpr std::string_view kUrlJihuTagListPrefix =
    "https://registry.jihulab.com/v2/";
constexpr std::string_view kTagListSuffix = "/tags/list";
// 极狐仓库中的发布镜像路径（换 token 的 scope 与 tag 列表 URL 共用）
constexpr std::string_view kNecessiRepoPath = "yincheng/necessi/release";
constexpr std::string_view kAgentRepoPath = "yincheng/greenseer/agent-node";
constexpr int64_t kHttpTimeoutSeconds = 10;

using UniquePtrCurl = std::unique_ptr<CURL, decltype(&curl_easy_cleanup)>;

size_t ImageVersionWriteFunction(void *contents, size_t size, size_t nmemb,
                                 void *userp) {
  static_cast<std::string *>(userp)->append(static_cast<char *>(contents),
                                            size * nmemb);
  return size * nmemb;
}

}  // namespace

// 极狐仓库两步列 tag（同一仓库路径下的发布镜像版本列表）：
// ① basic auth 换 JWT token（scope 按仓库路径拼）② Bearer token 列 tag。
// 账号按仓库传入：necessi 仓库用 necessi 账号，agent-node 仓库用 greenseer 账号
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
bool ListVersionsForRepo(const std::string &repo_path,
                         const std::string &username,
                         const std::string &password,
                         std::vector<std::string> &versions) {
  UniquePtrCurl const curl{curl_easy_init(), curl_easy_cleanup};
  if (!curl) {
    LOG(ERROR) << "curl_easy_init failed";
    return false;
  }

  if (username.empty() || password.empty()) {
    LOG(ERROR) << "JihuLab username and password are not set";
    return false;
  }

  std::string response;

  const std::string auth_url =
      std::string(kUrlJihuAuthPrefix) + repo_path + ":pull";
  curl_easy_setopt(curl.get(), CURLOPT_URL, auth_url.c_str());
  curl_easy_setopt(curl.get(), CURLOPT_USERNAME, username.data());
  curl_easy_setopt(curl.get(), CURLOPT_PASSWORD, password.data());
  curl_easy_setopt(curl.get(), CURLOPT_WRITEFUNCTION,
                   ImageVersionWriteFunction);
  curl_easy_setopt(curl.get(), CURLOPT_WRITEDATA, &response);
  curl_easy_setopt(curl.get(), CURLOPT_TIMEOUT, kHttpTimeoutSeconds);

  CURLcode ret = curl_easy_perform(curl.get());
  if (ret != CURLE_OK) {
    LOG(ERROR) << "Request failed: " << auth_url
               << ", CURL error: " << curl_easy_strerror(ret);
    return false;
  }

  std::string auth{"Authorization: Bearer "};
  try {
    const bsoncxx::document::value doc = bsoncxx::from_json(response);
    auth.append(doc["token"].get_string().value);
  } catch (const std::exception &e) {
    LOG(ERROR) << "Exception: " << e.what();
    return false;
  }

  curl_easy_reset(curl.get());
  response.clear();
  const std::string tag_list_url = std::string(kUrlJihuTagListPrefix) +
                                   repo_path + std::string(kTagListSuffix);
  curl_easy_setopt(curl.get(), CURLOPT_URL, tag_list_url.c_str());
  curl_easy_setopt(curl.get(), CURLOPT_WRITEFUNCTION,
                   ImageVersionWriteFunction);
  curl_easy_setopt(curl.get(), CURLOPT_WRITEDATA, &response);
  curl_easy_setopt(curl.get(), CURLOPT_TIMEOUT, kHttpTimeoutSeconds);
  curl_slist *const headers = curl_slist_append(nullptr, auth.c_str());
  curl_easy_setopt(curl.get(), CURLOPT_HTTPHEADER, headers);
  ret = curl_easy_perform(curl.get());
  curl_slist_free_all(headers);
  if (ret != CURLE_OK) {
    LOG(ERROR) << "Request failed: " << tag_list_url
               << ", CURL error: " << curl_easy_strerror(ret);
    return false;
  }

  try {
    const bsoncxx::document::value doc = bsoncxx::from_json(response);
    for (const auto &tag : doc["tags"].get_array().value) {
      const auto tag_str = tag.get_string().value;
      if (IsStringMatchVersionPattern(tag_str)) {
        versions.emplace_back(tag_str);
      }
    }
  } catch (const std::exception &e) {
    LOG(ERROR) << "Exception: " << e.what();
    return false;
  }
  return true;
}

// static：实现不依赖任何成员状态（flags 全局配置）
bool RegistryClient::ListRemoteVersions(std::vector<std::string> &versions) {
  return ListVersionsForRepo(
      std::string(kNecessiRepoPath), absl::GetFlag(FLAGS_necessi_jihu_username),
      absl::GetFlag(FLAGS_necessi_jihu_password), versions);
}

// static：实现不依赖任何成员状态（flags 全局配置）
bool RegistryClient::ListAgentRemoteVersions(
    std::vector<std::string> &versions) {
  return ListVersionsForRepo(
      std::string(kAgentRepoPath), absl::GetFlag(FLAGS_greenseer_jihu_username),
      absl::GetFlag(FLAGS_greenseer_jihu_password), versions);
}

namespace {

// 构造 docker pull 用的 auth json（base64 前形态）；serveraddress 固定极狐仓库
std::string MakeDockerAuthJsonFor(const std::string &username,
                                  const std::string &password) {
  using bsoncxx::builder::basic::kvp;
  const auto doc = bsoncxx::builder::basic::make_document(
      kvp("username", username), kvp("password", password),
      kvp("serveraddress", kNecessiJihuRegistry.data()));
  return bsoncxx::to_json(doc);
}

}  // namespace

// static：实现不依赖任何成员状态（flags 全局配置）
std::string RegistryClient::MakeDockerAuthJson() {
  return MakeDockerAuthJsonFor(absl::GetFlag(FLAGS_necessi_jihu_username),
                               absl::GetFlag(FLAGS_necessi_jihu_password));
}

// static：实现不依赖任何成员状态（flags 全局配置）
std::string RegistryClient::MakeGreenseerDockerAuthJson() {
  return MakeDockerAuthJsonFor(absl::GetFlag(FLAGS_greenseer_jihu_username),
                               absl::GetFlag(FLAGS_greenseer_jihu_password));
}

}  // namespace greenseer
