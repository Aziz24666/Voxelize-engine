#pragma once

#include <array>
#include <cstddef>

namespace voxelize::core {

struct FrameTimingSnapshot final {
    std::size_t sample_count{};
    double average_seconds{};
    double p50_seconds{};
    double p95_seconds{};
    double p99_seconds{};
};

class FrameProfiler final {
public:
    static constexpr std::size_t kWindowSize = 20000;

    void RecordFrame(double frame_seconds) noexcept;
    [[nodiscard]] FrameTimingSnapshot Snapshot() const noexcept;

private:
    std::array<double, kWindowSize> samples_{};
    std::size_t next_index_{};
    std::size_t sample_count_{};
};

} // namespace voxelize::core
