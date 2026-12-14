#pragma once

namespace voxelize::core {

[[noreturn]] void AssertionFailed(const char* expression, const char* file, int line);

} // namespace voxelize::core

#ifndef NDEBUG
#define VOXELIZE_ASSERT(condition) \
    do { \
        if (!(condition)) { \
            ::voxelize::core::AssertionFailed(#condition, __FILE__, __LINE__); \
        } \
    } while (false)
#else
#define VOXELIZE_ASSERT(condition) static_cast<void>(sizeof(condition))
#endif
