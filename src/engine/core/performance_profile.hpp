#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace voxelize::core {

enum class PerformanceTier {
    Low,
    Medium,
    High,
};

enum class ResourcePool : std::size_t {
    World,
    Assets,
    Simulation,
    Renderer,
    Count,
};

inline constexpr std::size_t kResourcePoolCount =
    static_cast<std::size_t>(ResourcePool::Count);

struct HardwareInfo final {
    std::size_t logical_cpu_cores{1};
    std::uint64_t physical_memory_bytes{};
};

struct PerformanceProfile final {
    PerformanceTier detected_tier{PerformanceTier::Low};
    PerformanceTier active_tier{PerformanceTier::Low};
    std::size_t worker_count{1};
    std::uint64_t memory_budget_bytes{};
    std::array<std::uint64_t, kResourcePoolCount> pool_budgets{};
};

[[nodiscard]] PerformanceTier ClassifyHardware(const HardwareInfo& hardware) noexcept;
[[nodiscard]] std::size_t SelectWorkerCount(std::size_t logical_cpu_cores) noexcept;
[[nodiscard]] PerformanceProfile SelectPerformanceProfile(
    const HardwareInfo& hardware,
    std::optional<PerformanceTier> requested_tier = std::nullopt) noexcept;
[[nodiscard]] std::string_view PerformanceTierName(PerformanceTier tier) noexcept;
[[nodiscard]] std::string_view ResourcePoolName(ResourcePool pool) noexcept;

} // namespace voxelize::core
