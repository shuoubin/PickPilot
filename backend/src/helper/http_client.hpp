#pragma once

#include <string>
#include <string_view>

namespace greenseer {

// HTTP 客户端辅助类，用于调用 necessi watchdog HTTP API
class HttpClient {
 public:
  // 发送 POST 请求
  // url: 完整的 URL (例如: http://192.168.1.100:18010/api/grab_data/counts)
  // body: JSON 格式的请求体
  // response_body: 返回的响应体（JSON 格式）
  // 返回: 是否成功
  static bool Post(const std::string &url, const std::string &body,
                   std::string &response_body);
};

}  // namespace greenseer
