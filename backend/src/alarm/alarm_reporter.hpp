#pragma once

#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include "crow/json.h"

namespace greenseer {

// 飞书富文本（msg_type=post）段落：由多个段组成，每段要么是纯文本，
// 要么是超链接（href 非空）。
struct RichTextSegment {
  std::string text;
  std::string href;  // 非空则该段为链接段（tag=a），否则为纯文本段（tag=text）
};

using RichTextLine = std::vector<RichTextSegment>;

// 飞书卡片模板参数：由飞书按模板 id/版本号渲染卡片。
struct FeishuCardTemplate {
  std::string template_id;
  std::string template_version_name;
  std::string template_variables_json;  // 模板变量 JSON（如
                                        // {"site_name":"上海一厂"}），
                                        // 空串则不携带 template_variable 字段
};

// 告警上报：飞书自定义机器人通知客户端，对应 notification_service.py
// 的发送通道。每个实例绑定一对 webhook/secret（即一个飞书群），可创建
// 多个实例区分推送目标（如工作群/预警群）。线程安全，可在 MQTT 报告
// 回调线程直接调用；发送失败仅记日志并返回 false。
//
// 签名校验：按飞书规范把 timestamp + "\n" + secret 作为 HMAC-SHA256 的
// key（待签明文为空串），Base64 后连同秒级 timestamp 一并写入请求体。
// webhook 或 secret 未配置时消息直接丢弃并返回 false。
class AlarmReporter {
 public:
  AlarmReporter(std::string webhook_url, std::string secret);

  // 文本消息（msg_type=text）
  bool SendText(const std::string &text, int timeout_seconds = 5);

  // 富文本消息（msg_type=post，lang 为 zh_cn / en_us）
  bool SendRichText(const std::string &title,
                    const std::vector<RichTextLine> &lines,
                    std::string_view lang = "zh_cn", int timeout_seconds = 5);

  // 卡片消息（msg_type=interactive，直接传完整 card JSON 结构）
  bool SendCard(const std::string &card_json, int timeout_seconds = 5);

  // 卡片模板消息（card.type=template，由飞书按模板 id/版本/变量渲染）
  bool SendCardTemplate(const FeishuCardTemplate &tpl, int timeout_seconds = 5);

 private:
  // 统一发送出口：payload 为完整消息体（含 msg_type），内部注入
  // timestamp/sign 后序列化 POST 到 webhook
  bool SignAndSend(crow::json::wvalue payload, int timeout_seconds);

  std::string webhook_url_;
  std::string secret_;
  std::mutex mutex_;  // 串行发送：飞书机器人限流 100 QPS，也避免并发写 curl
};

}  // namespace greenseer
