#include "keepalived_config.hpp"

#include <absl/strings/str_format.h>
#include <google/protobuf/repeated_ptr_field.h>

#include <string>

#include "server_util.pb.h"

namespace greenseer {

namespace {

std::string VipRoleToKeepalivedState(VipRole role) {
  if (role == VIP_ROLE_MASTER) {
    return "MASTER";
  }
  return "BACKUP";
}

std::string RenderVrrpInstance(const VipConfig &config) {
  std::string conf;
  conf +=
      absl::StrFormat("vrrp_instance VI_%u {\n", config.virtual_router_id());
  conf += absl::StrFormat("    state %s\n",
                          VipRoleToKeepalivedState(config.role()));
  conf += absl::StrFormat("    interface %s\n", config.interface_name());
  conf +=
      absl::StrFormat("    virtual_router_id %u\n", config.virtual_router_id());
  conf += absl::StrFormat("    priority %u\n", config.priority());
  conf += "    advert_int 1\n";
  if (config.nopreempt()) {
    conf += "    nopreempt\n";
  }
  conf += "    authentication {\n";
  conf += "        auth_type PASS\n";
  conf += absl::StrFormat("        auth_pass %s\n", config.auth_pass());
  conf += "    }\n";
  conf += "    virtual_ipaddress {\n";
  conf += absl::StrFormat("        %s/%u\n", config.virtual_ip(),
                          config.prefix_len());
  conf += "    }\n\n";
  conf += absl::StrFormat(
      "    notify_master \"/usr/local/bin/agent_vip_notify.sh MASTER %s\"\n",
      config.virtual_ip());
  conf += absl::StrFormat(
      "    notify_backup \"/usr/local/bin/agent_vip_notify.sh BACKUP %s\"\n",
      config.virtual_ip());
  conf += absl::StrFormat(
      "    notify_fault \"/usr/local/bin/agent_vip_notify.sh FAULT %s\"\n",
      config.virtual_ip());
  conf += "}\n";
  return conf;
}

}  // namespace

std::string RenderKeepalivedConf(
    const google::protobuf::RepeatedPtrField<VipConfig> &configs) {
  std::string router_id;
  std::string instances;
  for (const auto &config : configs) {
    if (config.role() == VIP_ROLE_UNSPECIFIED) {
      continue;
    }
    if (router_id.empty()) {
      router_id = config.router_id();
    }
    instances += RenderVrrpInstance(config);
    instances += "\n";
  }
  if (instances.empty()) {
    return "";
  }

  std::string conf;
  conf += "global_defs {\n";
  conf += absl::StrFormat("    router_id %s\n", router_id);
  conf += "}\n\n";
  conf += instances;
  return conf;
}

}  // namespace greenseer
