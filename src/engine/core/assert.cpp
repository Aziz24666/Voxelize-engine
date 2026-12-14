#include "core/assert.hpp"

#include "core/logger.hpp"

#include <cstdlib>
#include <sstream>

namespace voxelize::core {

[[noreturn]] void AssertionFailed(const char* expression, const char* file, int line) {
    std::ostringstream message;
    message << "Assertion failed: " << expression << " (" << file << ':' << line << ')';
    Log(LogLevel::Critical, message.str());
    std::abort();
}

} // namespace voxelize::core
