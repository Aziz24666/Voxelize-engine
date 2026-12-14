#pragma once

#include <cstddef>

#include <taskflow/taskflow.hpp>

namespace voxelize::jobs {

class JobSystem final {
public:
    explicit JobSystem(std::size_t worker_count = 0);

    [[nodiscard]] std::size_t WorkerCount() const noexcept;
    [[nodiscard]] tf::Future<void> Run(tf::Taskflow& taskflow);

private:
    static std::size_t ResolveWorkerCount(std::size_t requested) noexcept;

    std::size_t worker_count_;
    tf::Executor executor_;
};

} // namespace voxelize::jobs
