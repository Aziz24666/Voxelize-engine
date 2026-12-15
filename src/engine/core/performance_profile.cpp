#include "core/performance_profile.hpp"

#include <algorithm>
#include <array>
#include <cstdint>

namespace voxelize::core {
namespace {

constexpr std::uint64_t kKiB = 1024ULL;
constexpr std::uint64_t kMiB = 1024ULL * kKiB;
constexpr std::uint64_t kGiB = 1024ULL * kMiB;
constexpr std::array<std::uint64_t, kResourcePoolCount> kPoolSharesPercent{45, 20, 10, 25};

std::uint64_t PercentOf(std::uint64_t value, std::uint64_t percent) noexcept {
    return (value / 100ULL) * percent + ((value % 100ULL) * percent) / 100ULL;
}

std::uint64_t ProfileMemoryBudget(
    std::uint64_t physical_memory_bytes,
    PerformanceTier tier) noexcept {
    if (physical_memory_bytes == 0) {
        // Unknown memory must never cause an optimistic automatic allocation budget.
        return kGiB;
    }

    switch (tier) {
    case PerformanceTier::Low:
        return std::min<std::uint64_t>(PercentOf(physical_memory_bytes, 20), 2ULL * kGiB);
    case PerformanceTier::Medium:
        return std::min<std::uint64_t>(PercentOf(physical_memory_bytes, 30), 6ULL * kGiB);
    case PerformanceTier::High:
        return std::min<std::uint64_t>(PercentOf(physical_memory_bytes, 35), 12ULL * kGiB);
    }
    return kGiB;
}

} // namespace

PerformanceTier ClassifyHardware(const HardwareInfo& hardware) noexcept {
    constexpr std::uint64_t kLowMemoryLimit = 8ULL * kGiB;
    constexpr std::uint64_t kMediumMemoryLimit = 16ULL * kGiB;

    if (hardware.physical_memory_bytes == 0 ||
        hardware.logical_cpu_cores <= 4 ||
        hardware.physical_memory_bytes <= kLowMemoryLimit) {
        return PerformanceTier::Low;
    }
    if (hardware.logical_cpu_cores <= 8 ||
        hardware.physical_memory_bytes <= kMediumMemoryLimit) {
        return PerformanceTier::Medium;
    }
    return PerformanceTier::High;
}

std::size_t SelectWorkerCount(std::size_t logical_cpu_cores) noexcept {
    if (logical_cpu_cores <= 1) {
        return 1;
    }
    return std::min<std::size_t>(logical_cpu_cores - 1, 8);
}

PerformanceProfile SelectPerformanceProfile(
    const HardwareInfo& hardware,
    std::optional<PerformanceTier> requested_tier) noexcept {
    PerformanceProfile profile;
    profile.detected_tier = ClassifyHardware(hardware);
    profile.active_tier = requested_tier.value_or(profile.detected_tier);
    profile.worker_count = SelectWorkerCount(hardware.logical_cpu_cores);
    profile.memory_budget_bytes =
        ProfileMemoryBudget(hardware.physical_memory_bytes, profile.active_tier);

    std::uint64_t assigned_bytes = 0;
    for (std::size_t i = 0; i < kResourcePoolCount; ++i) {
        const std::uint64_t pool_bytes =
            i + 1 == kResourcePoolCount
                ? profile.memory_budget_bytes - assigned_bytes
                : PercentOf(profile.memory_budget_bytes, kPoolSharesPercent[i]);
        profile.pool_budgets[i] = pool_bytes;
        assigned_bytes += pool_bytes;
    }
    return profile;
}

std::string_view PerformanceTierName(PerformanceTier tier) noexcept {
    switch (tier) {
    case PerformanceTier::Low:
        return "low";
    case PerformanceTier::Medium:
        return "medium";
    case PerformanceTier::High:
        return "high";
    }
    return "unknown";
}

std::string_view ResourcePoolName(ResourcePool pool) noexcept {
    switch (pool) {
    case ResourcePool::World:
        return "world";
    case ResourcePool::Assets:
        return "assets";
    case ResourcePool::Simulation:
        return "simulation";
    case ResourcePool::Renderer:
        return "renderer";
    case ResourcePool::Count:
        break;
    }
    return "unknown";
}

} // namespace voxelize::core
