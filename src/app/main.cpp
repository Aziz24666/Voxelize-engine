#include "core/frame_clock.hpp"
#include "core/logger.hpp"
#include "jobs/job_system.hpp"
#include "platform/sdl_application.hpp"

#include <charconv>
#include <chrono>
#include <cstddef>
#include <iostream>
#include <string>
#include <string_view>
#include <thread>

int main(int argc, char** argv) {
    bool headless = false;
    std::size_t frame_limit = 0;

    for (int i = 1; i < argc; ++i) {
        const std::string_view argument(argv[i]);
        if (argument == "--headless") {
            headless = true;
        } else if (argument == "--frames") {
            if (i + 1 >= argc) {
                std::cerr << "--frames requires a positive integer\n";
                return 2;
            }

            const std::string_view value(argv[++i]);
            const auto result = std::from_chars(
                value.data(),
                value.data() + value.size(),
                frame_limit);
            if (result.ec != std::errc{} ||
                result.ptr != value.data() + value.size() ||
                frame_limit == 0) {
                std::cerr << "--frames requires a positive integer\n";
                return 2;
            }
        } else if (argument == "--help") {
            std::cout << "Voxelize Engine " << VOXELIZE_VERSION << "\n"
                      << "Usage: voxelize_editor [--headless] [--frames count]\n";
            return 0;
        } else {
            std::cerr << "Unknown argument: " << argument << '\n';
            return 2;
        }
    }

    if (headless && frame_limit == 0) {
        frame_limit = 1;
    }

    voxelize::platform::SdlApplication application;
    const auto status = application.Initialize(headless, "Voxelize Engine", 1280, 720);
    if (!status) {
        voxelize::core::Log(voxelize::core::LogLevel::Critical, status.Message());
        return 1;
    }

    voxelize::jobs::JobSystem jobs;
    voxelize::core::FrameClock clock;
    voxelize::core::Log(
        voxelize::core::LogLevel::Info,
        headless ? "Native foundation started in headless mode."
                 : "Native foundation window opened.");

    std::size_t completed_frames = 0;
    bool running = true;
    while (running && (frame_limit == 0 || completed_frames < frame_limit)) {
        const voxelize::platform::InputState input = application.PumpEvents();
        running = !input.quit_requested && !input.escape_pressed;
        const double delta_seconds = clock.TickSeconds();
        (void)delta_seconds;

        ++completed_frames;
        if (running) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }

    const std::string workers_message =
        "Worker threads available: " + std::to_string(jobs.WorkerCount());
    voxelize::core::Log(voxelize::core::LogLevel::Debug, workers_message);
    return 0;
}
