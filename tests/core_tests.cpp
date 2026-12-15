#include "core/frame_clock.hpp"
#include "core/frame_profiler.hpp"
#include "core/memory_resource.hpp"
#include "core/performance_profile.hpp"
#include "core/resource_budget.hpp"
#include "core/status.hpp"
#include "jobs/job_system.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>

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

TEST(PerformanceProfileTests, ClassifiesHardwareConservatively) {
    constexpr std::uint64_t kGiB = 1024ULL * 1024ULL * 1024ULL;
    EXPECT_EQ(
        voxelize::core::ClassifyHardware({4, 8 * kGiB}),
        voxelize::core::PerformanceTier::Low);
    EXPECT_EQ(
        voxelize::core::ClassifyHardware({8, 16 * kGiB}),
        voxelize::core::PerformanceTier::Medium);
    EXPECT_EQ(
        voxelize::core::ClassifyHardware({16, 32 * kGiB}),
        voxelize::core::PerformanceTier::High);
    EXPECT_EQ(
        voxelize::core::ClassifyHardware({16, 0}),
        voxelize::core::PerformanceTier::Low);
}

TEST(PerformanceProfileTests, CapsWorkersAndSplitsMemoryBudget) {
    constexpr std::uint64_t kGiB = 1024ULL * 1024ULL * 1024ULL;
    EXPECT_EQ(voxelize::core::SelectWorkerCount(0), 1U);
    EXPECT_EQ(voxelize::core::SelectWorkerCount(1), 1U);
    EXPECT_EQ(voxelize::core::SelectWorkerCount(2), 1U);
    EXPECT_EQ(voxelize::core::SelectWorkerCount(64), 8U);

    const auto profile = voxelize::core::SelectPerformanceProfile({8, 16 * kGiB});
    std::uint64_t split_total = 0;
    for (const std::uint64_t pool_budget : profile.pool_budgets) {
        split_total += pool_budget;
    }
    EXPECT_EQ(profile.detected_tier, voxelize::core::PerformanceTier::Medium);
    EXPECT_EQ(profile.active_tier, voxelize::core::PerformanceTier::Medium);
    EXPECT_EQ(profile.worker_count, 7U);
    EXPECT_EQ(split_total, profile.memory_budget_bytes);
    EXPECT_GT(profile.memory_budget_bytes, 0U);
}

TEST(ResourceBudgetTests, RejectsOvercommitAndReleasesMovedReservation) {
    const std::array<std::uint64_t, voxelize::core::kResourcePoolCount> capacities{
        100, 50, 0, 25};
    voxelize::core::ResourceBudgetManager budgets(capacities);

    auto reservation = budgets.TryReserve(voxelize::core::ResourcePool::World, 80);
    ASSERT_TRUE(reservation.has_value());
    EXPECT_FALSE(budgets.TryReserve(voxelize::core::ResourcePool::World, 21).has_value());
    EXPECT_FALSE(budgets.TryReserve(voxelize::core::ResourcePool::Simulation, 1).has_value());
    EXPECT_FALSE(budgets.TryReserve(static_cast<voxelize::core::ResourcePool>(99), 1).has_value());

    auto moved_reservation = std::move(*reservation);
    EXPECT_FALSE(static_cast<bool>(*reservation));
    EXPECT_EQ(moved_reservation.Bytes(), 80U);
    EXPECT_EQ(budgets.Snapshot().total_reserved_bytes, 80U);

    moved_reservation.Release();
    EXPECT_EQ(budgets.Snapshot().total_reserved_bytes, 0U);
    EXPECT_TRUE(budgets.TryReserve(voxelize::core::ResourcePool::World, 100).has_value());
}

TEST(FrameProfilerTests, ReportsRollingFrameTimePercentiles) {
    voxelize::core::FrameProfiler profiler;
    profiler.RecordFrame(0.001);
    profiler.RecordFrame(0.002);
    profiler.RecordFrame(0.003);
    profiler.RecordFrame(0.004);
    profiler.RecordFrame(-1.0);
    profiler.RecordFrame(std::numeric_limits<double>::quiet_NaN());

    const auto snapshot = profiler.Snapshot();
    EXPECT_EQ(snapshot.sample_count, 4U);
    EXPECT_NEAR(snapshot.average_seconds, 0.0025, 1e-9);
    EXPECT_NEAR(snapshot.p50_seconds, 0.002, 1e-9);
    EXPECT_NEAR(snapshot.p95_seconds, 0.004, 1e-9);
    EXPECT_NEAR(snapshot.p99_seconds, 0.004, 1e-9);
}
