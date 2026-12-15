#pragma once

#include "core/performance_profile.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>

namespace voxelize::core {

struct ResourcePoolUsage final {
    std::uint64_t capacity_bytes{};
    std::uint64_t reserved_bytes{};
};

struct ResourceBudgetSnapshot final {
    std::uint64_t total_capacity_bytes{};
    std::uint64_t total_reserved_bytes{};
    std::array<ResourcePoolUsage, kResourcePoolCount> pools{};
};

class ResourceBudgetManager final {
    struct State;

public:
    class Reservation final {
    public:
        Reservation() noexcept = default;
        ~Reservation();
        Reservation(const Reservation&) = delete;
        Reservation& operator=(const Reservation&) = delete;
        Reservation(Reservation&& other) noexcept;
        Reservation& operator=(Reservation&& other) noexcept;

        [[nodiscard]] explicit operator bool() const noexcept;
        [[nodiscard]] ResourcePool Pool() const noexcept;
        [[nodiscard]] std::uint64_t Bytes() const noexcept;
        void Release() noexcept;

    private:
        friend class ResourceBudgetManager;
        Reservation(std::shared_ptr<State> state, ResourcePool pool, std::uint64_t bytes) noexcept;

        std::shared_ptr<State> state_;
        ResourcePool pool_{ResourcePool::World};
        std::uint64_t bytes_{};
    };

    explicit ResourceBudgetManager(
        const std::array<std::uint64_t, kResourcePoolCount>& pool_budgets);

    [[nodiscard]] std::optional<Reservation> TryReserve(
        ResourcePool pool,
        std::uint64_t bytes);
    [[nodiscard]] ResourceBudgetSnapshot Snapshot() const;

private:
    std::shared_ptr<State> state_;
};

} // namespace voxelize::core
