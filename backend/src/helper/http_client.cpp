#include "http_client.hpp"

#include <curl/curl.h>

#include <cstdint>
#include <string>

#include "absl/log/log.h"

namespace greenseer {

namespace {
const int64_t k_http_timeout_seconds = 10;

// libcurl 写回调：将响应体追加到 std::string
size_t WriteCallback(void *contents, size_t size, size_t nmemb, void *userp) {
  size_t const total = size * nmemb;
  static_cast<std::string *>(userp)->append(static_cast<const char *>(contents),
                                            total);
  return total;
}
}  // namespace

bool HttpClient::Post(const std::string &url, const std::string &body,
                      std::string &response_body) {
  CURL *curl = curl_easy_init();
  if (curl == nullptr) {
    LOG(ERROR) << "Failed to initialize CURL";
    return false;
  }

  response_body.clear();

  struct curl_slist *headers = nullptr;
  headers = curl_slist_append(headers, "Content-Type: application/json");

  curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
  curl_easy_setopt(curl, CURLOPT_POST, 1L);
  curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
  curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, body.size());
  curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
  curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, WriteCallback);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response_body);
  curl_easy_setopt(curl, CURLOPT_TIMEOUT,
                   static_cast<long>(k_http_timeout_seconds));

  CURLcode const res = curl_easy_perform(curl);

  bool success = false;
  if (res == CURLE_OK) {
    long /* NOLINT(google-runtime-int) */ response_code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &response_code);
    if (static_cast<int64_t>(response_code) >= 400) {
      LOG(ERROR) << "HTTP error " << response_code << ", url: " << url;
    } else {
      success = true;
    }
  } else {
    LOG(ERROR) << "CURL request failed: " << curl_easy_strerror(res)
               << ", url: " << url;
  }

  curl_slist_free_all(headers);
  curl_easy_cleanup(curl);

  return success;
}

}  // namespace greenseer
