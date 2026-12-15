#pragma once

#include "core/status.hpp"

#include <memory>

struct SDL_Window;

namespace voxelize::renderer {

class VulkanRenderer final {
public:
    VulkanRenderer();
    ~VulkanRenderer();

    VulkanRenderer(const VulkanRenderer&) = delete;
    VulkanRenderer& operator=(const VulkanRenderer&) = delete;

    [[nodiscard]] core::Status Initialize(SDL_Window* window);
    [[nodiscard]] core::Status Render();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace voxelize::renderer
