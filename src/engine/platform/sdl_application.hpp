#pragma once

#include "core/status.hpp"

#include <string_view>

struct SDL_Window;

namespace voxelize::platform {

struct InputState {
    bool quit_requested{false};
    bool escape_pressed{false};
    bool reset_camera_pressed{false};
    float move_forward_axis{};
    float move_right_axis{};
    float move_vertical_axis{};
    float look_horizontal_axis{};
    float look_vertical_axis{};
};

class SdlApplication final {
public:
    SdlApplication() = default;
    ~SdlApplication();

    SdlApplication(const SdlApplication&) = delete;
    SdlApplication& operator=(const SdlApplication&) = delete;

    [[nodiscard]] core::Status Initialize(
        bool headless,
        std::string_view title,
        int width,
        int height,
        bool require_vulkan_window = true);
    [[nodiscard]] InputState PumpEvents() const noexcept;
    [[nodiscard]] SDL_Window* Window() const noexcept { return window_; }

private:
    void Shutdown() noexcept;

    SDL_Window* window_{nullptr};
    bool initialized_{false};
};

} // namespace voxelize::platform
