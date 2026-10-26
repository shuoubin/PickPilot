#include "device_auth_api.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>

#include "absl/strings/ascii.h"
#include "crow/app.h"
#include "crow/common.h"
#include "crow/http_request.h"
#include "crow/http_response.h"
#include "db/device_dao.hpp"
#include "device_auth_http.pb.h"
#include "http/proto_json.hpp"

namespace greenseer {

namespace {

constexpr size_t kSha256HexLength = 64;
constexpr size_t kMaxControllerIdLength = 128;

// ek_pub_sha 契约：录入侧 Sha256Hex 恒产小写 64 位十六进制
// （device_dao 的 VerifyEkPub 核对保证库里全是该格式），查询侧同样校验
bool IsValidEkPubSha(std::string_view sha) {
  return sha.size() == kSha256HexLength &&
         std::all_of(sha.begin(), sha.end(), [](unsigned char sha_char) {
           return std::isxdigit(sha_char);
         });
}

}  // namespace

DeviceAuthApi::DeviceAuthApi(crow::SimpleApp &app,
                             ProtoJsonResponder &responder,
                             DeviceDao &device_dao)
    : app_(app), responder_(responder), device_dao_(device_dao) {}

crow::status DeviceAuthApi::LookupServerHandler(
    const std::string &ek_pub_sha, LookupServerDeviceHttpResponse &res) {
  std::string ek_pub;
  if (device_dao_.GetByEkPubSha(ek_pub_sha, ek_pub)) {
    res.set_registered(true);
    res.set_ek_pub(std::move(ek_pub));
  }
  return crow::status::OK;
}

crow::status DeviceAuthApi::LookupArmHandler(const std::string &controller_id,
                                             LookupArmDeviceHttpResponse &res) {
  res.set_registered(device_dao_.ExistsByControllerId(controller_id));
  return crow::status::OK;
}

void DeviceAuthApi::Register() {
  CROW_ROUTE((app_), "/api/device-auth/server")
      .methods("GET"_method)([this](const crow::request &req) {
        const char *value = req.url_params.get("ek_pub_sha");
        const std::string_view sha =
            value == nullptr ? std::string_view{} : std::string_view(value);
        if (!IsValidEkPubSha(sha)) {
          return crow::response(crow::status::BAD_REQUEST);
        }
        // 库中恒为小写（Sha256Hex 产出），查询前归一化
        const std::string normalized = absl::AsciiStrToLower(sha);
        return GetHandler<LookupServerDeviceHttpResponse>(
            responder_,
            [this, &normalized](LookupServerDeviceHttpResponse &response) {
              return LookupServerHandler(normalized, response);
            });
      });

  CROW_ROUTE((app_), "/api/device-auth/arm")
      .methods("GET"_method)([this](const crow::request &req) {
        const char *value = req.url_params.get("controller_id");
        const std::string_view controller_id =
            value == nullptr ? std::string_view{} : std::string_view(value);
        if (controller_id.empty() ||
            controller_id.size() > kMaxControllerIdLength) {
          return crow::response(crow::status::BAD_REQUEST);
        }
        return GetHandler<LookupArmDeviceHttpResponse>(
            responder_, [this, arm_id = std::string(controller_id)](
                            LookupArmDeviceHttpResponse &response) {
              return LookupArmHandler(arm_id, response);
            });
      });
}

}  // namespace greenseer
