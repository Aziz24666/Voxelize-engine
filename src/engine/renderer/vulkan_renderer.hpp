#pragma once

#include "renderer/renderer_types.hpp"

#include <memory>
#include <span>

struct SDL_Window;

namespace voxelize::renderer {

class VulkanRenderer final {
public:
    VulkanRenderer();
    ~VulkanRenderer();

    VulkanRenderer(const VulkanRenderer&) = delete;
    VulkanRenderer& operator=(const VulkanRenderer&) = delete;

    [[nodiscard]] core::Status Initialize(
        SDL_Window* window,
        GpuPreference gpu_preference = GpuPreference::Automatic);
    [[nodiscard]] core::Status CreateMesh(const geometry::MeshData& mesh, MeshHandle& handle);
    [[nodiscard]] core::Status DestroyMesh(MeshHandle handle);
    [[nodiscard]] core::Status Render(
        std::span<const MeshHandle> visible_meshes,
        const CameraState& camera = {});
    [[nodiscard]] bool GpuTimestampsAvailable() const noexcept;
    [[nodiscard]] core::Status FinalizeGpuTimings();
    [[nodiscard]] core::FrameTimingSnapshot GpuTimingSnapshot() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace voxelize::renderer
