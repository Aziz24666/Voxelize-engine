#pragma once

#include <chrono>

namespace voxelize::core {

class FrameClock final {
public:
    using Clock = std::chrono::steady_clock;

    FrameClock();

    void Reset() noexcept;
    [[nodiscard]] double TickSeconds() noexcept;
    [[nodiscard]] double ElapsedSeconds() const noexcept;

private:
    Clock::time_point start_;
    Clock::time_point previous_;
};

} // namespace voxelize::core
