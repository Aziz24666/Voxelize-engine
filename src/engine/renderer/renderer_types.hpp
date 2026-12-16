#pragma once

#include "core/frame_profiler.hpp"
#include "core/status.hpp"
#include "geometry/mesh_data.hpp"

#include <array>
#include <cstdint>
#include <limits>
#include <span>

struct SDL_Window;

namespace voxelize::renderer {

struct MeshHandle final {
    static constexpr std::uint32_t kInvalidIndex = std::numeric_limits<std::uint32_t>::max();

    std::uint64_t renderer_identifier{};
    std::uint32_t index{kInvalidIndex};
    std::uint32_t generation{};

    [[nodiscard]] constexpr bool IsValid() const noexcept {
        return renderer_identifier != 0 && index != kInvalidIndex && generation != 0;
    }

    friend constexpr bool operator==(MeshHandle, MeshHandle) noexcept = default;
};

static_assert(sizeof(MeshHandle) == 16);

struct CameraState final {
    std::array<float, 3> position{34.0F, 18.0F, 33.0F};
    float yaw_radians{-2.5175696F};
    float pitch_radians{-0.42655604F};
};

enum class GpuPreference : std::uint8_t {
    Automatic,
    Integrated,
    Discrete,
};

} // namespace voxelize::renderer
