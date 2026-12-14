#include "core/frame_clock.hpp"
#include "core/memory_resource.hpp"
#include "core/status.hpp"
#include "jobs/job_system.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <cstddef>

TEST(StatusTests, PreservesErrorCodeAndMessage) {
    const auto status = voxelize::core::Status::Error(
        voxelize::core::StatusCode::RuntimeError,
        "expected failure");

    EXPECT_FALSE(status.IsOk());
    EXPECT_EQ(status.Code(), voxelize::core::StatusCode::RuntimeError);
    EXPECT_EQ(status.Message(), "expected failure");
}

TEST(FrameClockTests, ReportsNonNegativeTimes) {
    voxelize::core::FrameClock clock;
    EXPECT_GE(clock.TickSeconds(), 0.0);
    EXPECT_GE(clock.ElapsedSeconds(), 0.0);
}

TEST(MemoryResourceTests, TracksLiveAndPeakBytes) {
    voxelize::core::TrackedMemoryResource resource;
    void* allocation = resource.allocate(128, alignof(std::max_align_t));

    EXPECT_EQ(resource.LiveBytes(), 128U);
    EXPECT_EQ(resource.PeakBytes(), 128U);
    EXPECT_EQ(resource.OutstandingAllocations(), 1U);

    resource.deallocate(allocation, 128, alignof(std::max_align_t));
    EXPECT_EQ(resource.LiveBytes(), 0U);
    EXPECT_EQ(resource.OutstandingAllocations(), 0U);
    EXPECT_EQ(resource.PeakBytes(), 128U);
}

TEST(JobSystemTests, RunsTasksInSubmittedGraph) {
    voxelize::jobs::JobSystem jobs(2);
    tf::Taskflow graph;
    std::atomic_int completed{0};

    graph.emplace([&completed] { completed.fetch_add(1, std::memory_order_relaxed); });
    graph.emplace([&completed] { completed.fetch_add(1, std::memory_order_relaxed); });

    jobs.Run(graph).get();
    EXPECT_EQ(completed.load(std::memory_order_relaxed), 2);
}
