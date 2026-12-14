#include "jobs/job_system.hpp"

#include <algorithm>
#include <thread>

namespace voxelize::jobs {

JobSystem::JobSystem(std::size_t worker_count)
    : worker_count_(ResolveWorkerCount(worker_count)),
      executor_(worker_count_) {}

std::size_t JobSystem::WorkerCount() const noexcept {
    return worker_count_;
}

tf::Future<void> JobSystem::Run(tf::Taskflow& taskflow) {
    return executor_.run(taskflow);
}

std::size_t JobSystem::ResolveWorkerCount(std::size_t requested) noexcept {
    if (requested > 0) {
        return requested;
    }

    const unsigned int hardware_threads = std::thread::hardware_concurrency();
    if (hardware_threads <= 1) {
        return 1;
    }

    return std::min<std::size_t>(static_cast<std::size_t>(hardware_threads - 1), 8);
}

} // namespace voxelize::jobs
