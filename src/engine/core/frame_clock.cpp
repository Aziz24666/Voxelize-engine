#include "core/frame_clock.hpp"

namespace voxelize::core {

FrameClock::FrameClock() {
    Reset();
}

void FrameClock::Reset() noexcept {
    start_ = Clock::now();
    previous_ = start_;
}

double FrameClock::TickSeconds() noexcept {
    const auto now = Clock::now();
    const double delta = std::chrono::duration<double>(now - previous_).count();
    previous_ = now;
    return delta;
}

double FrameClock::ElapsedSeconds() const noexcept {
    return std::chrono::duration<double>(Clock::now() - start_).count();
}

} // namespace voxelize::core
