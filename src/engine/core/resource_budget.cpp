#include "core/resource_budget.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <mutex>
#include <utility>

namespace voxelize::core {
namespace {

[[nodiscard]] bool IsValidPool(ResourcePool pool) noexcept {
    return static_cast<std::size_t>(pool) < kResourcePoolCount;
}

[[nodiscard]] std::uint64_t SaturatingAdd(std::uint64_t left, std::uint64_t right) noexcept {
    if (right > std::numeric_limits<std::uint64_t>::max() - left) {
        return std::numeric_limits<std::uint64_t>::max();
    }
    return left + right;
}

} // namespace

struct ResourceBudgetManager::State final {
    explicit State(const std::array<std::uint64_t, kResourcePoolCount>& budgets)
        : capacities(budgets) {}

    mutable std::mutex mutex;
    std::array<std::uint64_t, kResourcePoolCount> capacities{};
    std::array<std::uint64_t, kResourcePoolCount> reserved{};
};

ResourceBudgetManager::Reservation::Reservation(
    std::shared_ptr<State> state,
    ResourcePool pool,
    std::uint64_t bytes) noexcept
    : state_(std::move(state)), pool_(pool), bytes_(bytes) {}

ResourceBudgetManager::Reservation::~Reservation() {
    Release();
}

ResourceBudgetManager::Reservation::Reservation(Reservation&& other) noexcept
    : state_(std::move(other.state_)), pool_(other.pool_), bytes_(std::exchange(other.bytes_, 0)) {}

ResourceBudgetManager::Reservation& ResourceBudgetManager::Reservation::operator=(
    Reservation&& other) noexcept {
    if (this != &other) {
        Release();
        state_ = std::move(other.state_);
        pool_ = other.pool_;
        bytes_ = std::exchange(other.bytes_, 0);
    }
    return *this;
}

ResourceBudgetManager::Reservation::operator bool() const noexcept {
    return static_cast<bool>(state_);
}

ResourcePool ResourceBudgetManager::Reservation::Pool() const noexcept {
    return pool_;
}

std::uint64_t ResourceBudgetManager::Reservation::Bytes() const noexcept {
    return bytes_;
}

void ResourceBudgetManager::Reservation::Release() noexcept {
    if (!state_) {
        return;
    }

    {
        std::lock_guard lock(state_->mutex);
        const std::size_t index = static_cast<std::size_t>(pool_);
        state_->reserved[index] -= bytes_;
    }
    state_.reset();
    bytes_ = 0;
}

ResourceBudgetManager::ResourceBudgetManager(
    const std::array<std::uint64_t, kResourcePoolCount>& pool_budgets)
    : state_(std::make_shared<State>(pool_budgets)) {}

std::optional<ResourceBudgetManager::Reservation> ResourceBudgetManager::TryReserve(
    ResourcePool pool,
    std::uint64_t bytes) {
    if (!IsValidPool(pool)) {
        return std::nullopt;
    }

    const std::size_t index = static_cast<std::size_t>(pool);
    std::lock_guard lock(state_->mutex);
    if (bytes > state_->capacities[index] - state_->reserved[index]) {
        return std::nullopt;
    }

    state_->reserved[index] += bytes;
    return Reservation(state_, pool, bytes);
}

ResourceBudgetSnapshot ResourceBudgetManager::Snapshot() const {
    ResourceBudgetSnapshot snapshot;
    std::lock_guard lock(state_->mutex);
    for (std::size_t i = 0; i < kResourcePoolCount; ++i) {
        snapshot.pools[i] = {state_->capacities[i], state_->reserved[i]};
        snapshot.total_capacity_bytes =
            SaturatingAdd(snapshot.total_capacity_bytes, state_->capacities[i]);
        snapshot.total_reserved_bytes =
            SaturatingAdd(snapshot.total_reserved_bytes, state_->reserved[i]);
    }
    return snapshot;
}

} // namespace voxelize::core
