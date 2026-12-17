#include "core/logger.hpp"

#include <iostream>
#include <mutex>

namespace voxelize::core {
namespace {
std::mutex g_log_mutex;

const char* LevelName(LogLevel level) noexcept {
    switch (level) {
    case LogLevel::Debug: return "DEBUG";
    case LogLevel::Info: return "INFO";
    case LogLevel::Warning: return "WARN";
    case LogLevel::Error: return "ERROR";
    case LogLevel::Critical: return "CRITICAL";
    }
    return "UNKNOWN";
}
} // namespace

void Log(LogLevel level, std::string_view message) {
    std::lock_guard lock(g_log_mutex);
    std::ostream& output = level >= LogLevel::Error ? std::cerr : std::cout;
    output << '[' << LevelName(level) << "] " << message << '\n' << std::flush;
}

} // namespace voxelize::core
