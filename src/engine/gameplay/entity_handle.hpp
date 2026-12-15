#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <type_traits>

namespace voxelize::gameplay {

struct EntityHandle final {
    static constexpr std::uint32_t kInvalidIndex = std::numeric_limits<std::uint32_t>::max();

    // Runtime-only identity prevents handles from aliasing across live worlds.
    std::uint64_t world_identifier{};
    std::uint32_t index{kInvalidIndex};
    std::uint32_t generation{};

    [[nodiscard]] constexpr bool IsValid() const noexcept {
        return world_identifier != 0 && index != kInvalidIndex && generation != 0;
    }

    friend constexpr bool operator==(EntityHandle, EntityHandle) noexcept = default;
};

struct PersistentEntityId final {
    std::uint64_t value{};

    friend constexpr bool operator==(PersistentEntityId, PersistentEntityId) noexcept = default;
};

struct Transform final {
    float x{};
    float y{};
    float z{};
};

struct Velocity final {
    float x{};
    float y{};
    float z{};
};

static_assert(std::is_standard_layout_v<EntityHandle>);
static_assert(std::is_trivially_copyable_v<EntityHandle>);
static_assert(sizeof(EntityHandle) == 16);
static_assert(offsetof(EntityHandle, index) == 8);
static_assert(offsetof(EntityHandle, generation) == 12);

} // namespace voxelize::gameplay
