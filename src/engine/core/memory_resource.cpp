#include "core/memory_resource.hpp"

namespace voxelize::core {

TrackedMemoryResource::TrackedMemoryResource(std::pmr::memory_resource* upstream) noexcept
    : upstream_(upstream) {}

std::size_t TrackedMemoryResource::LiveBytes() const noexcept {
    return live_bytes_.load(std::memory_order_relaxed);
}

std::size_t TrackedMemoryResource::PeakBytes() const noexcept {
    return peak_bytes_.load(std::memory_order_relaxed);
}

std::size_t TrackedMemoryResource::OutstandingAllocations() const noexcept {
    return outstanding_allocations_.load(std::memory_order_relaxed);
}

void* TrackedMemoryResource::do_allocate(std::size_t bytes, std::size_t alignment) {
    void* pointer = upstream_->allocate(bytes, alignment);
    const std::size_t live = live_bytes_.fetch_add(bytes, std::memory_order_relaxed) + bytes;
    outstanding_allocations_.fetch_add(1, std::memory_order_relaxed);

    std::size_t peak = peak_bytes_.load(std::memory_order_relaxed);
    while (peak < live &&
           !peak_bytes_.compare_exchange_weak(peak, live, std::memory_order_relaxed)) {
    }

    return pointer;
}

void TrackedMemoryResource::do_deallocate(
    void* pointer,
    std::size_t bytes,
    std::size_t alignment) {
    upstream_->deallocate(pointer, bytes, alignment);
    live_bytes_.fetch_sub(bytes, std::memory_order_relaxed);
    outstanding_allocations_.fetch_sub(1, std::memory_order_relaxed);
}

bool TrackedMemoryResource::do_is_equal(
    const std::pmr::memory_resource& other) const noexcept {
    return this == &other;
}

} // namespace voxelize::core
