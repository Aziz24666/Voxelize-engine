#pragma once

#include "core/status.hpp"
#include "geometry/mesh_data.hpp"

#include <cstdint>
#include <limits>
#include <memory>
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

class VulkanRenderer final {
public:
    VulkanRenderer();
    ~VulkanRenderer();

    VulkanRenderer(const VulkanRenderer&) = delete;
    VulkanRenderer& operator=(const VulkanRenderer&) = delete;

    [[nodiscard]] core::Status Initialize(SDL_Window* window);
    [[nodiscard]] core::Status CreateMesh(const geometry::MeshData& mesh, MeshHandle& handle);
    [[nodiscard]] core::Status DestroyMesh(MeshHandle handle);
    [[nodiscard]] core::Status Render(std::span<const MeshHandle> visible_meshes);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace voxelize::renderer
