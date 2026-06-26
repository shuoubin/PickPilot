#pragma once

#include <cstdint>
#include <string>

#include "absl/flags/declare.h"

ABSL_DECLARE_FLAG(std::string, necessi_host_path);
ABSL_DECLARE_FLAG(std::string, necessi_container_path);
ABSL_DECLARE_FLAG(std::string, necessi_jihu_username);
ABSL_DECLARE_FLAG(std::string, necessi_jihu_password);
ABSL_DECLARE_FLAG(uint16_t, tunnel_port);
ABSL_DECLARE_FLAG(std::string, tunnel_tls_cert);
ABSL_DECLARE_FLAG(std::string, tunnel_tls_key);
ABSL_DECLARE_FLAG(std::string, tunnel_tls_client_ca);
ABSL_DECLARE_FLAG(bool, tunnel_insecure);
ABSL_DECLARE_FLAG(int, agent_offline_seconds);
