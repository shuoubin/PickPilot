#include "alarm_reporter.hpp"

#include <absl/log/log.h>
#include <crow/json.h>
#include <curl/curl.h>
#include <curl/easy.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace greenseer {

namespace {

using UniquePtrCurl = std::unique_ptr<CURL, decltype(&curl_easy_cleanup)>;

// 飞书自定义机器人签名：key = timestamp + "\n" + secret，待签明文为空串，
// HMAC-SHA256 后 Base64（与 notification_service.py 的 _feishu_sign 一致）。
std::string FeishuSign(const std::string &secret, int64_t timestamp) {
  const std::string key = std::to_string(timestamp) + "\n" + secret;
  std::array<unsigned char, EVP_MAX_MD_SIZE> digest{};
  unsigned int digest_len = 0;
  if (HMAC(EVP_sha256(), key.data(), static_cast<int>(key.size()), nullptr, 0,
           digest.data(), &digest_len) == nullptr) {
    LOG(ERROR) << "AlarmReporter: HMAC-SHA256 failed";
    return "";
  }
  // EVP_EncodeBlock 输出无换行，缓冲区按 4*((n+2)/3)+1 预留
  std::array<unsigned char, EVP_ENCODE_LENGTH(EVP_MAX_MD_SIZE)> encoded{};
  const int encoded_len = EVP_EncodeBlock(encoded.data(), digest.data(),
                                          static_cast<int>(digest_len));
  return std::string(encoded.begin(), encoded.begin() + encoded_len);
}

// curl 写回调：把飞书 API 响应体追加到字符串
size_t WriteCallback(void *contents, size_t size, size_t nmemb, void *userp) {
  static_cast<std::string *>(userp)->append(static_cast<char *>(contents),
                                            size * nmemb);
  return size * nmemb;
}

}  // namespace

AlarmReporter::AlarmReporter(std::string webhook_url, std::string secret)
    : webhook_url_(std::move(webhook_url)), secret_(std::move(secret)) {}

bool AlarmReporter::SendText(const std::string &text, int timeout_seconds) {
  crow::json::wvalue payload;
  payload["msg_type"] = "text";
  payload["content"]["text"] = text;
  return SignAndSend(std::move(payload), timeout_seconds);
}

bool AlarmReporter::SendRichText(const std::string &title,
                                 const std::vector<RichTextLine> &lines,
                                 std::string_view lang, int timeout_seconds) {
  // content 为二维段落结构：[[{tag,text}, ...], ...]
  crow::json::wvalue::list paragraphs;
  for (const RichTextLine &line : lines) {
    crow::json::wvalue::list segments;
    for (const RichTextSegment &segment : line) {
      crow::json::wvalue item;
      if (segment.href.empty()) {
        item["tag"] = "text";
        item["text"] = segment.text;
      } else {
        item["tag"] = "a";
        item["text"] = segment.text;
        item["href"] = segment.href;
      }
      segments.emplace_back(std::move(item));
    }
    // wvalue 没有 list&& 构造，先经 operator=(list&&) 移动，再整体移入
    crow::json::wvalue paragraph;
    paragraph = std::move(segments);
    paragraphs.push_back(std::move(paragraph));
  }
  crow::json::wvalue payload;
  payload["msg_type"] = "post";
  crow::json::wvalue &post = payload["content"]["post"][std::string(lang)];
  post["title"] = title;
  post["content"] = std::move(paragraphs);
  return SignAndSend(std::move(payload), timeout_seconds);
}

bool AlarmReporter::SendCard(const std::string &card_json,
                             int timeout_seconds) {
  // card_json 是完整 card JSON 结构；先解析校验再装入消息体
  const crow::json::rvalue card = crow::json::load(card_json);
  if (card.t() == crow::json::type::Null) {
    LOG(ERROR) << "AlarmReporter: invalid card JSON: " << card_json;
    return false;
  }
  crow::json::wvalue payload;
  payload["msg_type"] = "interactive";
  payload["card"] = crow::json::wvalue(card);
  return SignAndSend(std::move(payload), timeout_seconds);
}

bool AlarmReporter::SendCardTemplate(const FeishuCardTemplate &tpl,
                                     int timeout_seconds) {
  crow::json::wvalue payload;
  payload["msg_type"] = "interactive";
  payload["card"]["type"] = "template";
  crow::json::wvalue &data = payload["card"]["data"];
  data["template_id"] = tpl.template_id;
  data["template_version_name"] = tpl.template_version_name;
  if (!tpl.template_variables_json.empty()) {
    const crow::json::rvalue variables =
        crow::json::load(tpl.template_variables_json);
    if (variables.t() == crow::json::type::Null) {
      LOG(ERROR) << "AlarmReporter: invalid template_variables_json: "
                 << tpl.template_variables_json;
      return false;
    }
    data["template_variable"] = crow::json::wvalue(variables);
  }
  return SignAndSend(std::move(payload), timeout_seconds);
}

// 统一发送出口：校验配置、注入签名、POST webhook，按 code==0 判定成功。
// 对应 notification_service.py 的 sign_and_send()。
bool AlarmReporter::SignAndSend(crow::json::wvalue payload,
                                int timeout_seconds) {
  if (webhook_url_.empty()) {
    LOG(WARNING)
        << "AlarmReporter: feishu webhook not configured, message dropped";
    return false;
  }
  if (secret_.empty()) {
    LOG(WARNING)
        << "AlarmReporter: feishu secret not configured, message dropped";
    return false;
  }
  const int64_t timestamp =
      std::chrono::duration_cast<std::chrono::seconds>(
          std::chrono::system_clock::now().time_since_epoch())
          .count();
  const std::string sign = FeishuSign(secret_, timestamp);
  if (sign.empty()) {
    return false;
  }
  // 注入签名：timestamp/sign 按飞书规范写入请求体
  payload["timestamp"] = std::to_string(timestamp);
  payload["sign"] = sign;

  const std::lock_guard<std::mutex> lock(mutex_);
  UniquePtrCurl const curl{curl_easy_init(), curl_easy_cleanup};
  if (!curl) {
    LOG(ERROR) << "AlarmReporter: curl_easy_init failed";
    return false;
  }
  curl_slist *headers = nullptr;
  headers = curl_slist_append(headers, "Content-Type: application/json");
  const std::string body = payload.dump();
  std::string response;
  curl_easy_setopt(curl.get(), CURLOPT_URL, webhook_url_.c_str());
  curl_easy_setopt(curl.get(), CURLOPT_HTTPHEADER, headers);
  curl_easy_setopt(curl.get(), CURLOPT_POSTFIELDS, body.c_str());
  curl_easy_setopt(curl.get(), CURLOPT_POSTFIELDSIZE,
                   static_cast<long>(body.size()));
  curl_easy_setopt(curl.get(), CURLOPT_TIMEOUT, timeout_seconds);
  curl_easy_setopt(curl.get(), CURLOPT_WRITEFUNCTION, WriteCallback);
  curl_easy_setopt(curl.get(), CURLOPT_WRITEDATA, &response);
  const CURLcode res = curl_easy_perform(curl.get());
  curl_slist_free_all(headers);
  if (res != CURLE_OK) {
    LOG(ERROR) << "AlarmReporter: webhook POST failed: "
               << curl_easy_strerror(res);
    return false;
  }
  // NOLINTNEXTLINE(google-runtime-int) -- curl API 要求 long*
  long http_code = 0;
  curl_easy_getinfo(curl.get(), CURLINFO_RESPONSE_CODE, &http_code);
  if (http_code != 200) {
    LOG(ERROR) << "AlarmReporter: webhook returned HTTP " << http_code << ": "
               << response;
    return false;
  }
  // 飞书 webhook 成功约定：HTTP 200 且 body 为 {"code":0,...}
  if (response.find("\"code\":0") == std::string::npos) {
    LOG(ERROR) << "AlarmReporter: feishu rejected message: " << response;
    return false;
  }
  LOG(INFO) << "AlarmReporter: feishu message sent";
  return true;
}

}  // namespace greenseer