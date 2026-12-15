#include "jobs/job_system.hpp"

#include "core/performance_profile.hpp"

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

    return core::SelectWorkerCount(std::thread::hardware_concurrency());
}

} // namespace voxelize::jobs
