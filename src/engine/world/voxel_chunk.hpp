#pragma once

#include "geometry/mesh_data.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace voxelize::world {

enum class VoxelType : std::uint8_t {
    Air = 0,
    Grass = 1,
    Dirt = 2,
    Stone = 3,
};

class VoxelChunk final {
public:
    static constexpr std::size_t kSize = 16;
    static constexpr std::size_t kVolume = kSize * kSize * kSize;

    VoxelChunk() = default;

    [[nodiscard]] bool SetBlock(int x, int y, int z, VoxelType type) noexcept;
    [[nodiscard]] VoxelType GetBlock(int x, int y, int z) const noexcept;
    [[nodiscard]] geometry::MeshData BuildMesh() const;

    [[nodiscard]] static VoxelChunk CreateDemoTerrain();

private:
    [[nodiscard]] static constexpr std::size_t Index(
        std::size_t x,
        std::size_t y,
        std::size_t z) noexcept {
        return (y * kSize + z) * kSize + x;
    }

    std::array<VoxelType, kVolume> blocks_{};
};

} // namespace voxelize::world
