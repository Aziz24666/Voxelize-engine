#include "platform/hardware_detection.hpp"

#include <SDL3/SDL_cpuinfo.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <thread>

namespace voxelize::platform {

core::HardwareInfo DetectHardware() noexcept {
    const int sdl_logical_cores = SDL_GetNumLogicalCPUCores();
    std::size_t logical_cores = sdl_logical_cores > 0
        ? static_cast<std::size_t>(sdl_logical_cores)
        : static_cast<std::size_t>(std::thread::hardware_concurrency());
    logical_cores = std::max<std::size_t>(logical_cores, 1);

    const int memory_mib = SDL_GetSystemRAM();
    const std::uint64_t memory_bytes = memory_mib > 0
        ? static_cast<std::uint64_t>(memory_mib) * 1024ULL * 1024ULL
        : 0;
    return {logical_cores, memory_bytes};
}

} // namespace voxelize::platform
