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

namespace greenseer {

namespace {

constexpr std::string_view kNecessiJihuRegistry = "registry.jihulab.com";
constexpr std::string_view kUrlJihuAuth =
    "https://jihulab.com/jwt/"
    "auth?service=container_registry&scope=repository:yincheng/necessi/"
    "release:pull";
constexpr std::string_view kUrlJihuTagList =
    "https://registry.jihulab.com/v2/yincheng/necessi/release/tags/list";
constexpr int64_t kHttpTimeoutSeconds = 10;

using UniquePtrCurl = std::unique_ptr<CURL, decltype(&curl_easy_cleanup)>;

size_t ImageVersionWriteFunction(void *contents, size_t size, size_t nmemb,
                                 void *userp) {
  static_cast<std::string *>(userp)->append(static_cast<char *>(contents),
                                            size * nmemb);
  return size * nmemb;
}

}  // namespace

// static：实现不依赖任何成员状态（flags 全局配置）
bool RegistryClient::ListRemoteVersions(std::vector<std::string> &versions) {
  UniquePtrCurl const curl{curl_easy_init(), curl_easy_cleanup};
  if (!curl) {
    LOG(ERROR) << "curl_easy_init failed";
    return false;
  }

  const auto username = absl::GetFlag(FLAGS_necessi_jihu_username);
  const auto password = absl::GetFlag(FLAGS_necessi_jihu_password);
  if (username.empty() || password.empty()) {
    LOG(ERROR) << "JihuLab username and password are not set";
    return false;
  }

  std::string response;

  curl_easy_setopt(curl.get(), CURLOPT_URL, kUrlJihuAuth.data());
  curl_easy_setopt(curl.get(), CURLOPT_USERNAME, username.data());
  curl_easy_setopt(curl.get(), CURLOPT_PASSWORD, password.data());
  curl_easy_setopt(curl.get(), CURLOPT_WRITEFUNCTION,
                   ImageVersionWriteFunction);
  curl_easy_setopt(curl.get(), CURLOPT_WRITEDATA, &response);
  curl_easy_setopt(curl.get(), CURLOPT_TIMEOUT, kHttpTimeoutSeconds);

  CURLcode ret = curl_easy_perform(curl.get());
  if (ret != CURLE_OK) {
    LOG(ERROR) << "Request failed: " << kUrlJihuAuth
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
  curl_easy_setopt(curl.get(), CURLOPT_URL, kUrlJihuTagList.data());
  curl_easy_setopt(curl.get(), CURLOPT_WRITEFUNCTION,
                   ImageVersionWriteFunction);
  curl_easy_setopt(curl.get(), CURLOPT_WRITEDATA, &response);
  curl_easy_setopt(curl.get(), CURLOPT_TIMEOUT, kHttpTimeoutSeconds);
  curl_slist *const headers = curl_slist_append(nullptr, auth.c_str());
  curl_easy_setopt(curl.get(), CURLOPT_HTTPHEADER, headers);
  ret = curl_easy_perform(curl.get());
  curl_slist_free_all(headers);
  if (ret != CURLE_OK) {
    LOG(ERROR) << "Request failed: " << kUrlJihuTagList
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
std::string RegistryClient::MakeDockerAuthJson() {
  using bsoncxx::builder::basic::kvp;
  const auto doc = bsoncxx::builder::basic::make_document(
      kvp("username", absl::GetFlag(FLAGS_necessi_jihu_username)),
      kvp("password", absl::GetFlag(FLAGS_necessi_jihu_password)),
      kvp("serveraddress", kNecessiJihuRegistry.data()));
  return bsoncxx::to_json(doc);
}

}  // namespace greenseer
