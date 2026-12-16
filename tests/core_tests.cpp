#include "core/frame_clock.hpp"
#include "core/frame_profiler.hpp"
#include "core/memory_resource.hpp"
#include "core/performance_profile.hpp"
#include "core/resource_budget.hpp"
#include "core/status.hpp"
#include "geometry/mesh_data.hpp"
#include "gameplay/entity_world.hpp"
#include "jobs/job_system.hpp"
#if !defined(VOXELIZE_USE_DILIGENT_RENDERER)
#include "renderer/vulkan_renderer.hpp"
#endif
#include "world/voxel_chunk.hpp"

#include <gtest/gtest.h>

#include <entt/entt.hpp>

#include <algorithm>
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

TEST(EntityWorldTests, RejectsStaleHandlesAfterSlotReuse) {
    voxelize::gameplay::EntityWorld world;
    const auto first = world.CreateEntity();
    ASSERT_TRUE(first.IsValid());
    ASSERT_TRUE(world.IsAlive(first));
    ASSERT_TRUE(world.DestroyEntity(first));

    const auto second = world.CreateEntity();
    ASSERT_TRUE(second.IsValid());
    EXPECT_EQ(second.index, first.index);
    EXPECT_GT(second.generation, first.generation);
    EXPECT_FALSE(world.IsAlive(first));
    EXPECT_FALSE(world.DestroyEntity(first));
    EXPECT_TRUE(world.IsAlive(second));
}

TEST(EntityWorldTests, RejectsHandlesFromAnotherWorld) {
    voxelize::gameplay::EntityWorld first_world;
    voxelize::gameplay::EntityWorld second_world;
    const auto first = first_world.CreateEntity();
    const auto second = second_world.CreateEntity();

    ASSERT_TRUE(first.IsValid());
    ASSERT_TRUE(second.IsValid());
    EXPECT_EQ(first.index, second.index);
    EXPECT_EQ(first.generation, second.generation);
    EXPECT_NE(first.world_identifier, second.world_identifier);
    EXPECT_FALSE(first_world.IsAlive(second));
    EXPECT_FALSE(second_world.IsAlive(first));
    EXPECT_FALSE(first_world.DestroyEntity(second));
    EXPECT_FALSE(first_world.SetTransform(second, {1.0f, 2.0f, 3.0f}));
}

TEST(EntityWorldTests, UpdatesAndRoundTripsVersionedEngineSnapshot) {
    voxelize::gameplay::EntityWorld world;
    const auto moving = world.CreateEntity();
    const auto stationary = world.CreateEntity();
    ASSERT_TRUE(world.SetTransform(moving, {1.0f, 2.0f, 3.0f}));
    ASSERT_TRUE(world.SetVelocity(moving, {2.0f, -1.0f, 0.5f}));
    ASSERT_TRUE(world.SetTransform(stationary, {9.0f, 8.0f, 7.0f}));
    const auto removed = world.CreateEntity();
    const auto removed_id = world.GetPersistentId(removed);
    ASSERT_TRUE(removed_id.has_value());
    ASSERT_TRUE(world.DestroyEntity(removed));
    const auto moving_id = world.GetPersistentId(moving);
    ASSERT_TRUE(moving_id.has_value());

    EXPECT_TRUE(world.Update(0.5f));
    const auto updated = world.GetTransform(moving);
    ASSERT_TRUE(updated.has_value());
    EXPECT_FLOAT_EQ(updated->x, 2.0f);
    EXPECT_FLOAT_EQ(updated->y, 1.5f);
    EXPECT_FLOAT_EQ(updated->z, 3.25f);
    EXPECT_FALSE(world.Update(-1.0f));

    const auto bytes = world.SaveSnapshot();
    voxelize::gameplay::EntityWorld restored;
    const auto old_restored_handle = restored.CreateEntity();
    ASSERT_TRUE(restored.LoadSnapshot(bytes));
    EXPECT_FALSE(restored.IsAlive(old_restored_handle));
    EXPECT_EQ(restored.EntityCount(), 2U);

    const auto restored_moving = restored.FindByPersistentId(*moving_id);
    ASSERT_TRUE(restored_moving.has_value());
    const auto restored_transform = restored.GetTransform(*restored_moving);
    ASSERT_TRUE(restored_transform.has_value());
    EXPECT_FLOAT_EQ(restored_transform->x, 2.0f);
    EXPECT_FLOAT_EQ(restored_transform->y, 1.5f);
    EXPECT_FLOAT_EQ(restored_transform->z, 3.25f);

    const auto next = restored.CreateEntity();
    const auto next_id = restored.GetPersistentId(next);
    ASSERT_TRUE(next_id.has_value());
    EXPECT_EQ(next_id->value, removed_id->value + 1);
}

TEST(EntityWorldTests, RejectsCorruptSnapshotsWithoutMutatingTheWorld) {
    voxelize::gameplay::EntityWorld source;
    const auto entity = source.CreateEntity();
    ASSERT_TRUE(source.SetTransform(entity, {1.0f, 2.0f, 3.0f}));
    auto bytes = source.SaveSnapshot();
    ASSERT_GT(bytes.size(), 4U);
    bytes[4] = std::byte{0x7f};

    voxelize::gameplay::EntityWorld target;
    const auto existing = target.CreateEntity();
    const auto result = target.LoadSnapshot(bytes);
    EXPECT_FALSE(result);
    EXPECT_TRUE(target.IsAlive(existing));
    EXPECT_EQ(target.EntityCount(), 1U);
}

TEST(EntityBackendCandidateTests, EnTTUsesTheSameEngineOwnedComponentTypes) {
    entt::registry registry;
    const entt::entity entity = registry.create();
    registry.emplace<voxelize::gameplay::Transform>(entity, 1.0f, 2.0f, 3.0f);
    registry.emplace<voxelize::gameplay::Velocity>(entity, 1.0f, 0.0f, -1.0f);

    registry.view<voxelize::gameplay::Transform, voxelize::gameplay::Velocity>().each(
        [](voxelize::gameplay::Transform& transform,
           const voxelize::gameplay::Velocity& velocity) {
            transform.x += velocity.x;
            transform.y += velocity.y;
            transform.z += velocity.z;
        });

    const auto& transform = registry.get<voxelize::gameplay::Transform>(entity);
    EXPECT_FLOAT_EQ(transform.x, 2.0f);
    EXPECT_FLOAT_EQ(transform.y, 2.0f);
    EXPECT_FLOAT_EQ(transform.z, 2.0f);
}

#if !defined(VOXELIZE_USE_DILIGENT_RENDERER)
TEST(VulkanRendererTests, RejectsMissingWindowBeforeLoadingVulkan) {
    voxelize::renderer::VulkanRenderer renderer;
    const auto result = renderer.Initialize(nullptr);
    EXPECT_FALSE(result);
    EXPECT_EQ(result.Code(), voxelize::core::StatusCode::InvalidArgument);
}

TEST(VulkanRendererTests, RejectsMeshCreationBeforeInitialization) {
    voxelize::renderer::VulkanRenderer renderer;
    voxelize::geometry::MeshData mesh;
    mesh.vertices = {
        {{0.0F, 0.0F, 0.0F}, {1.0F, 0.0F, 0.0F}},
        {{1.0F, 0.0F, 0.0F}, {0.0F, 1.0F, 0.0F}},
        {{0.0F, 1.0F, 0.0F}, {0.0F, 0.0F, 1.0F}},
    };
    mesh.indices = {0, 1, 2};
    voxelize::renderer::MeshHandle handle;

    const auto result = renderer.CreateMesh(mesh, handle);

    EXPECT_FALSE(result);
    EXPECT_EQ(result.Code(), voxelize::core::StatusCode::RuntimeError);
    EXPECT_FALSE(handle.IsValid());
}
#endif

TEST(VoxelChunkTests, SingleBlockProducesSixVisibleFaces) {
    voxelize::world::VoxelChunk chunk;
    ASSERT_TRUE(chunk.SetBlock(2, 3, 4, voxelize::world::VoxelType::Stone));

    const auto mesh = chunk.BuildMesh();

    EXPECT_EQ(mesh.vertices.size(), 24U);
    EXPECT_EQ(mesh.indices.size(), 36U);
    EXPECT_TRUE(voxelize::geometry::IsValidTriangleMesh(mesh));
    constexpr std::array<std::array<float, 3>, 6> expected_normals{{
        {{0.0F, 0.0F, 1.0F}}, {{0.0F, 0.0F, -1.0F}},
        {{1.0F, 0.0F, 0.0F}}, {{-1.0F, 0.0F, 0.0F}},
        {{0.0F, 1.0F, 0.0F}}, {{0.0F, -1.0F, 0.0F}},
    }};
    for (std::size_t face = 0; face < expected_normals.size(); ++face) {
        const auto& vertex = mesh.vertices[face * 4];
        EXPECT_EQ(vertex.normal[0], expected_normals[face][0]);
        EXPECT_EQ(vertex.normal[1], expected_normals[face][1]);
        EXPECT_EQ(vertex.normal[2], expected_normals[face][2]);
        EXPECT_EQ(vertex.material_id, 3U);
    }
}

TEST(VoxelChunkTests, GrassFacesCarryMaterialTilesNormalsAndUvs) {
    voxelize::world::VoxelChunk chunk;
    ASSERT_TRUE(chunk.SetBlock(0, 0, 0, voxelize::world::VoxelType::Grass));

    const auto mesh = chunk.BuildMesh();

    ASSERT_EQ(mesh.vertices.size(), 24U);
    constexpr std::array<std::uint32_t, 6> expected_materials{1U, 1U, 1U, 1U, 0U, 2U};
    for (std::size_t face = 0; face < expected_materials.size(); ++face) {
        const std::size_t first_vertex = face * 4;
        EXPECT_EQ(mesh.vertices[first_vertex].material_id, expected_materials[face]);
        EXPECT_FLOAT_EQ(mesh.vertices[first_vertex].uv[0], 0.0F);
        EXPECT_FLOAT_EQ(mesh.vertices[first_vertex].uv[1], 0.0F);
        EXPECT_FLOAT_EQ(mesh.vertices[first_vertex + 2].uv[0], 1.0F);
        EXPECT_FLOAT_EQ(mesh.vertices[first_vertex + 2].uv[1], 1.0F);
        EXPECT_TRUE(mesh.vertices[first_vertex].normal[0] != 0.0F ||
                    mesh.vertices[first_vertex].normal[1] != 0.0F ||
                    mesh.vertices[first_vertex].normal[2] != 0.0F);
    }
}

TEST(MeshDataTests, RejectsInvalidIndicesAndNonFiniteVertices) {
    voxelize::geometry::MeshData mesh;
    mesh.vertices = {
        {{0.0F, 0.0F, 0.0F}, {1.0F, 0.0F, 0.0F}},
        {{1.0F, 0.0F, 0.0F}, {0.0F, 1.0F, 0.0F}},
        {{0.0F, 1.0F, 0.0F}, {0.0F, 0.0F, 1.0F}},
    };
    mesh.indices = {0, 1, 2};
    ASSERT_TRUE(voxelize::geometry::IsValidTriangleMesh(mesh));

    mesh.indices[2] = 3;
    EXPECT_FALSE(voxelize::geometry::IsValidTriangleMesh(mesh));
    mesh.indices[2] = 2;
    mesh.vertices[0].position[0] = std::numeric_limits<float>::infinity();
    EXPECT_FALSE(voxelize::geometry::IsValidTriangleMesh(mesh));
    mesh.vertices[0].position[0] = 0.0F;
    mesh.vertices[0].normal[1] = 0.0F;
    EXPECT_FALSE(voxelize::geometry::IsValidTriangleMesh(mesh));
}

TEST(VoxelChunkTests, AdjacentBlocksHideTheirSharedFace) {
    voxelize::world::VoxelChunk chunk;
    ASSERT_TRUE(chunk.SetBlock(2, 3, 4, voxelize::world::VoxelType::Stone));
    ASSERT_TRUE(chunk.SetBlock(3, 3, 4, voxelize::world::VoxelType::Stone));

    const auto mesh = chunk.BuildMesh();

    EXPECT_EQ(mesh.vertices.size(), 40U);
    EXPECT_EQ(mesh.indices.size(), 60U);
    EXPECT_TRUE(voxelize::geometry::IsValidTriangleMesh(mesh));
}

TEST(VoxelChunkTests, AdjacentChunksHideSharedFacesOnEveryAxis) {
    using voxelize::world::VoxelChunk;
    using NeighborMember = const VoxelChunk* voxelize::world::VoxelChunkNeighbors::*;
    struct AdjacencyCase final {
        int x;
        int y;
        int z;
        int neighbor_x;
        int neighbor_y;
        int neighbor_z;
        NeighborMember neighbor_side;
        NeighborMember reverse_side;
    };
    constexpr std::array<AdjacencyCase, 6> cases{{
        {15, 8, 8, 0, 8, 8, &voxelize::world::VoxelChunkNeighbors::positive_x,
         &voxelize::world::VoxelChunkNeighbors::negative_x},
        {0, 8, 8, 15, 8, 8, &voxelize::world::VoxelChunkNeighbors::negative_x,
         &voxelize::world::VoxelChunkNeighbors::positive_x},
        {8, 15, 8, 8, 0, 8, &voxelize::world::VoxelChunkNeighbors::positive_y,
         &voxelize::world::VoxelChunkNeighbors::negative_y},
        {8, 0, 8, 8, 15, 8, &voxelize::world::VoxelChunkNeighbors::negative_y,
         &voxelize::world::VoxelChunkNeighbors::positive_y},
        {8, 8, 15, 8, 8, 0, &voxelize::world::VoxelChunkNeighbors::positive_z,
         &voxelize::world::VoxelChunkNeighbors::negative_z},
        {8, 8, 0, 8, 8, 15, &voxelize::world::VoxelChunkNeighbors::negative_z,
         &voxelize::world::VoxelChunkNeighbors::positive_z},
    }};

    for (const auto& test_case : cases) {
        VoxelChunk chunk;
        VoxelChunk neighbor;
        ASSERT_TRUE(chunk.SetBlock(test_case.x, test_case.y, test_case.z,
            voxelize::world::VoxelType::Stone));
        ASSERT_TRUE(neighbor.SetBlock(test_case.neighbor_x, test_case.neighbor_y,
            test_case.neighbor_z, voxelize::world::VoxelType::Stone));

        voxelize::world::VoxelChunkNeighbors chunk_neighbors{};
        voxelize::world::VoxelChunkNeighbors neighbor_neighbors{};
        chunk_neighbors.*(test_case.neighbor_side) = &neighbor;
        neighbor_neighbors.*(test_case.reverse_side) = &chunk;
        const auto chunk_mesh = chunk.BuildMesh({}, chunk_neighbors);
        const auto neighbor_mesh = neighbor.BuildMesh({}, neighbor_neighbors);

        EXPECT_EQ(chunk_mesh.vertices.size(), 20U);
        EXPECT_EQ(chunk_mesh.indices.size(), 30U);
        EXPECT_EQ(neighbor_mesh.vertices.size(), 20U);
        EXPECT_EQ(neighbor_mesh.indices.size(), 30U);
    }
}

TEST(VoxelChunkTests, ChunkCoordinatesPlaceMeshInWorldSpace) {
    voxelize::world::VoxelChunk chunk;
    ASSERT_TRUE(chunk.SetBlock(0, 0, 0, voxelize::world::VoxelType::Stone));

    const auto mesh = chunk.BuildMesh({2, -1, 3});

    ASSERT_EQ(mesh.vertices.size(), 24U);
    float min_x = std::numeric_limits<float>::max();
    float max_x = std::numeric_limits<float>::lowest();
    float min_y = std::numeric_limits<float>::max();
    float max_y = std::numeric_limits<float>::lowest();
    float min_z = std::numeric_limits<float>::max();
    float max_z = std::numeric_limits<float>::lowest();
    for (const auto& vertex : mesh.vertices) {
        min_x = std::min(min_x, vertex.position[0]);
        max_x = std::max(max_x, vertex.position[0]);
        min_y = std::min(min_y, vertex.position[1]);
        max_y = std::max(max_y, vertex.position[1]);
        min_z = std::min(min_z, vertex.position[2]);
        max_z = std::max(max_z, vertex.position[2]);
    }
    EXPECT_FLOAT_EQ(min_x, 32.0F);
    EXPECT_FLOAT_EQ(max_x, 33.0F);
    EXPECT_FLOAT_EQ(min_y, -16.0F);
    EXPECT_FLOAT_EQ(max_y, -15.0F);
    EXPECT_FLOAT_EQ(min_z, 48.0F);
    EXPECT_FLOAT_EQ(max_z, 49.0F);
}

TEST(VoxelChunkTests, DemoTerrainIsNonEmptyAndBoundsChecked) {
    auto chunk = voxelize::world::VoxelChunk::CreateDemoTerrain();
    const auto mesh = chunk.BuildMesh();

    EXPECT_NE(chunk.GetBlock(0, 0, 0), voxelize::world::VoxelType::Air);
    EXPECT_EQ(chunk.GetBlock(-1, 0, 0), voxelize::world::VoxelType::Air);
    EXPECT_FALSE(chunk.SetBlock(16, 0, 0, voxelize::world::VoxelType::Stone));
    EXPECT_FALSE(mesh.vertices.empty());
    EXPECT_TRUE(voxelize::geometry::IsValidTriangleMesh(mesh));
}
