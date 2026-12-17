#include "platform/sdl_application.hpp"
#include "core/logger.hpp"

#include <SDL3/SDL.h>

#include <string>

namespace voxelize::platform {

SdlApplication::~SdlApplication() {
    Shutdown();
}

core::Status SdlApplication::Initialize(
    bool headless,
    std::string_view title,
    int width,
    int height,
    bool require_vulkan_window) {
    if (initialized_) {
        return core::Status::Error(
            core::StatusCode::AlreadyInitialized,
            "SDL application is already initialized");
    }
    if (width <= 0 || height <= 0) {
        return core::Status::Error(
            core::StatusCode::InvalidArgument,
            "Window dimensions must be positive");
    }

    const SDL_InitFlags flags = headless
        ? SDL_INIT_EVENTS
        : SDL_INIT_VIDEO | SDL_INIT_EVENTS;

    core::Log(core::LogLevel::Debug, headless
        ? "SDL initializing in headless mode."
        : "SDL initializing the Windows video subsystem.");
    if (!SDL_Init(flags)) {
        return core::Status::Error(
            core::StatusCode::InitializationFailed,
            std::string("SDL_Init failed: ") + SDL_GetError());
    }
    core::Log(core::LogLevel::Debug, "SDL subsystem initialization completed.");

    if (!headless) {
        const std::string owned_title(title);
        SDL_WindowFlags window_flags = SDL_WINDOW_RESIZABLE;
        if (require_vulkan_window) {
            window_flags |= SDL_WINDOW_VULKAN;
        }
        core::Log(core::LogLevel::Debug, "SDL creating the application window.");
        window_ = SDL_CreateWindow(
            owned_title.c_str(),
            width,
            height,
            window_flags);
        if (window_ == nullptr) {
            const std::string error = std::string("SDL_CreateWindow failed: ") + SDL_GetError();
            SDL_Quit();
            return core::Status::Error(core::StatusCode::InitializationFailed, error);
        }
        core::Log(core::LogLevel::Debug, "SDL application window created.");
    }

    initialized_ = true;
    return core::Status::Ok();
}

InputState SdlApplication::PumpEvents() const noexcept {
    InputState input;
    SDL_Event event{};

    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_EVENT_QUIT) {
            input.quit_requested = true;
        } else if (event.type == SDL_EVENT_KEY_DOWN &&
                   event.key.key == SDLK_ESCAPE &&
                   !event.key.repeat) {
            input.escape_pressed = true;
        }
    }

    if (window_ != nullptr &&
        (SDL_GetWindowFlags(window_) & SDL_WINDOW_INPUT_FOCUS) != 0) {
        const bool* keyboard = SDL_GetKeyboardState(nullptr);
        if (keyboard != nullptr) {
            const auto pressed = [keyboard](SDL_Scancode key) noexcept {
                return keyboard[key] ? 1.0F : 0.0F;
            };
            input.move_forward_axis = pressed(SDL_SCANCODE_W) - pressed(SDL_SCANCODE_S);
            input.move_right_axis = pressed(SDL_SCANCODE_D) - pressed(SDL_SCANCODE_A);
            input.move_vertical_axis = pressed(SDL_SCANCODE_E) - pressed(SDL_SCANCODE_Q);
            input.look_horizontal_axis = pressed(SDL_SCANCODE_RIGHT) - pressed(SDL_SCANCODE_LEFT);
            input.look_vertical_axis = pressed(SDL_SCANCODE_UP) - pressed(SDL_SCANCODE_DOWN);
        }
    }

    return input;
}

void SdlApplication::Shutdown() noexcept {
    if (window_ != nullptr) {
        SDL_DestroyWindow(window_);
        window_ = nullptr;
    }
    if (initialized_) {
        SDL_Quit();
        initialized_ = false;
    }
}

} // namespace voxelize::platform
