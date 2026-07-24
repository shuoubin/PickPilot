#pragma once

#include <cstdint>
#include <string>

#include "absl/flags/declare.h"

ABSL_DECLARE_FLAG(std::string, necessi_host_path);
ABSL_DECLARE_FLAG(std::string, necessi_container_path);
ABSL_DECLARE_FLAG(std::string, necessi_jihu_username);
ABSL_DECLARE_FLAG(std::string, necessi_jihu_password);
ABSL_DECLARE_FLAG(int32_t, necessi_memory_mb);
ABSL_DECLARE_FLAG(int, agent_offline_seconds);
