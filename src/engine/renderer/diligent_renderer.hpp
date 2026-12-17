#pragma once

#include "renderer/renderer_types.hpp"

#include <memory>
#include <span>

namespace voxelize::renderer {

// Diligent backend used by default on Windows. Its public API deliberately
// matches the Vulkan adapter so the app can render the same meshes through
// either implementation.
class DiligentRenderer final {
public:
    DiligentRenderer();
    ~DiligentRenderer();

    DiligentRenderer(const DiligentRenderer&) = delete;
    DiligentRenderer& operator=(const DiligentRenderer&) = delete;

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
