#pragma once

#include <string>

#include "absl/flags/declare.h"

ABSL_DECLARE_FLAG(std::string, necessi_data_path);
ABSL_DECLARE_FLAG(double, disk_cleanup_threshold);
ABSL_DECLARE_FLAG(int, disk_check_interval_seconds);
ABSL_DECLARE_FLAG(std::string, necessi_models_path);
