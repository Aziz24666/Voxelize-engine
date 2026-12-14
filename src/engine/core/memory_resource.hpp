#pragma once

#include <atomic>
#include <cstddef>
#include <memory_resource>

namespace voxelize::core {

class TrackedMemoryResource final : public std::pmr::memory_resource {
public:
    explicit TrackedMemoryResource(
        std::pmr::memory_resource* upstream = std::pmr::new_delete_resource()) noexcept;

    [[nodiscard]] std::size_t LiveBytes() const noexcept;
    [[nodiscard]] std::size_t PeakBytes() const noexcept;
    [[nodiscard]] std::size_t OutstandingAllocations() const noexcept;

private:
    void* do_allocate(std::size_t bytes, std::size_t alignment) override;
    void do_deallocate(void* pointer, std::size_t bytes, std::size_t alignment) override;
    [[nodiscard]] bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override;

    std::pmr::memory_resource* upstream_;
    std::atomic<std::size_t> live_bytes_{0};
    std::atomic<std::size_t> peak_bytes_{0};
    std::atomic<std::size_t> outstanding_allocations_{0};
};

} // namespace voxelize::core
