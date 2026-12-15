#include "platform/sdl_application.hpp"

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
    int height) {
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

    if (!SDL_Init(flags)) {
        return core::Status::Error(
            core::StatusCode::InitializationFailed,
            std::string("SDL_Init failed: ") + SDL_GetError());
    }

    if (!headless) {
        const std::string owned_title(title);
        window_ = SDL_CreateWindow(
            owned_title.c_str(),
            width,
            height,
            SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE);
        if (window_ == nullptr) {
            const std::string error = std::string("SDL_CreateWindow failed: ") + SDL_GetError();
            SDL_Quit();
            return core::Status::Error(core::StatusCode::InitializationFailed, error);
        }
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
