#pragma once

#include <string_view>

namespace voxelize::core {

enum class LogLevel {
    Debug,
    Info,
    Warning,
    Error,
    Critical
};

void Log(LogLevel level, std::string_view message);

} // namespace voxelize::core
