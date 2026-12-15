#include "core/frame_profiler.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace voxelize::core {
namespace {

[[nodiscard]] std::size_t PercentileIndex(std::size_t count, std::size_t percentile) noexcept {
    const std::size_t rank = (count * percentile + 99) / 100;
    return rank == 0 ? 0 : std::min(rank - 1, count - 1);
}

} // namespace

void FrameProfiler::RecordFrame(double frame_seconds) noexcept {
    if (!std::isfinite(frame_seconds) || frame_seconds < 0.0) {
        return;
    }
    samples_[next_index_] = frame_seconds;
    next_index_ = (next_index_ + 1) % kWindowSize;
    sample_count_ = std::min(sample_count_ + 1, kWindowSize);
}

FrameTimingSnapshot FrameProfiler::Snapshot() const noexcept {
    FrameTimingSnapshot snapshot;
    snapshot.sample_count = sample_count_;
    if (sample_count_ == 0) {
        return snapshot;
    }

    std::array<double, kWindowSize> ordered{};
    double total = 0.0;
    const std::size_t first_index = sample_count_ == kWindowSize ? next_index_ : 0;
    for (std::size_t i = 0; i < sample_count_; ++i) {
        const double sample = samples_[(first_index + i) % kWindowSize];
        ordered[i] = sample;
        total += sample;
    }
    std::sort(ordered.begin(), ordered.begin() + static_cast<std::ptrdiff_t>(sample_count_));

    snapshot.average_seconds = total / static_cast<double>(sample_count_);
    snapshot.p50_seconds = ordered[PercentileIndex(sample_count_, 50)];
    snapshot.p95_seconds = ordered[PercentileIndex(sample_count_, 95)];
    snapshot.p99_seconds = ordered[PercentileIndex(sample_count_, 99)];
    return snapshot;
}

} // namespace voxelize::core
