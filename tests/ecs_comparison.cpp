#include "gameplay/entity_world.hpp"

#include <entt/entt.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <limits>
#include <vector>

namespace {

using voxelize::gameplay::EntityHandle;
using voxelize::gameplay::EntityWorld;
using voxelize::gameplay::Transform;
using voxelize::gameplay::Velocity;

constexpr std::size_t kEntityCount = 20000;
constexpr std::size_t kWarmupFrames = 10;
constexpr std::size_t kFramesPerSample = 30;
constexpr std::size_t kSampleCount = 5;
constexpr float kDeltaSeconds = 1.0f / 60.0f;

class EnTtWorld final {
public:
    explicit EnTtWorld(std::size_t entity_count) {
        handles_.reserve(entity_count);
        native_entities_.reserve(entity_count);
        for (std::size_t i = 0; i < entity_count; ++i) {
            const entt::entity native = registry_.create();
            const float seed = static_cast<float>(i % 17);
            registry_.emplace<Transform>(native, Transform{seed, seed * 0.5f, -seed});
            registry_.emplace<Velocity>(native, Velocity{0.25f, -0.5f, 0.75f});
            handles_.push_back({static_cast<std::uint32_t>(i), 1});
            native_entities_.push_back(native);
        }
    }

    void Update() {
        registry_.view<Transform, Velocity>().each([](Transform& transform, const Velocity& velocity) {
            transform.x += velocity.x * kDeltaSeconds;
            transform.y += velocity.y * kDeltaSeconds;
            transform.z += velocity.z * kDeltaSeconds;
        });
    }

    [[nodiscard]] double Checksum() const {
        double checksum = 0.0;
        for (std::size_t i = 0; i < handles_.size(); ++i) {
            const entt::entity entity = native_entities_[handles_[i].index];
            if (registry_.valid(entity)) {
                const Transform& transform = registry_.get<Transform>(entity);
                checksum += static_cast<double>(transform.x) + transform.y + transform.z;
            }
        }
        return checksum;
    }

    [[nodiscard]] std::size_t EntityCount() const noexcept {
        return registry_.storage<entt::entity>()->size();
    }

private:
    entt::registry registry_;
    std::vector<EntityHandle> handles_;
    std::vector<entt::entity> native_entities_;
};

template <typename UpdateFunction>
std::array<double, kSampleCount> Measure(UpdateFunction&& update) {
    std::array<double, kSampleCount> samples{};
    for (std::size_t sample = 0; sample < samples.size(); ++sample) {
        const auto start = std::chrono::steady_clock::now();
        for (std::size_t frame = 0; frame < kFramesPerSample; ++frame) {
            update();
        }
        const auto end = std::chrono::steady_clock::now();
        samples[sample] = std::chrono::duration<double, std::milli>(end - start).count();
    }
    std::sort(samples.begin(), samples.end());
    return samples;
}

} // namespace

int main() {
    EntityWorld flecs_world;
    std::vector<EntityHandle> flecs_handles;
    flecs_handles.reserve(kEntityCount);
    EnTtWorld entt_world(kEntityCount);

    for (std::size_t i = 0; i < kEntityCount; ++i) {
        const EntityHandle entity = flecs_world.CreateEntity();
        const float seed = static_cast<float>(i % 17);
        if (!entity.IsValid() ||
            !flecs_world.SetTransform(entity, {seed, seed * 0.5f, -seed}) ||
            !flecs_world.SetVelocity(entity, {0.25f, -0.5f, 0.75f})) {
            std::cerr << "Flecs entity setup failed at index " << i << '\n';
            return 1;
        }
        flecs_handles.push_back(entity);
    }
    if (entt_world.EntityCount() != kEntityCount || flecs_world.EntityCount() != kEntityCount) {
        std::cerr << "ECS candidate entity counts do not match the requested workload.\n";
        return 1;
    }

    for (std::size_t i = 0; i < kWarmupFrames; ++i) {
        if (!flecs_world.Update(kDeltaSeconds)) {
            return 1;
        }
        entt_world.Update();
    }

    const auto flecs_samples = Measure([&flecs_world] {
        if (!flecs_world.Update(kDeltaSeconds)) {
            std::abort();
        }
    });
    const auto entt_samples = Measure([&entt_world] { entt_world.Update(); });
    const double flecs_checksum = [&] {
        double sum = 0.0;
        for (const EntityHandle entity : flecs_handles) {
            const auto transform = flecs_world.GetTransform(entity);
            if (!transform) {
                return std::numeric_limits<double>::quiet_NaN();
            }
            sum += static_cast<double>(transform->x) + transform->y + transform->z;
        }
        return sum;
    }();
    const double entt_checksum = entt_world.Checksum();
    if (!std::isfinite(flecs_checksum) || !std::isfinite(entt_checksum) ||
        std::abs(flecs_checksum - entt_checksum) > 0.1) {
        std::cerr << "ECS candidates produced different query results: "
                  << flecs_checksum << " vs " << entt_checksum << '\n';
        return 1;
    }

    const double flecs_median = flecs_samples[kSampleCount / 2];
    const double entt_median = entt_samples[kSampleCount / 2];
    std::cout << std::fixed << std::setprecision(3)
              << "ECS update query comparison: " << kEntityCount << " entities, "
              << kWarmupFrames << " warmup frames, " << kFramesPerSample << " frames/sample, "
              << kSampleCount << " samples (median)\n"
              << "  Flecs through EntityWorld: " << flecs_median << " ms/sample\n"
              << "  EnTT registry view:       " << entt_median << " ms/sample\n"
              << "  Matching result checksum: " << flecs_checksum << '\n'
              << "Timings are CI-runner observations, not low-end hardware guarantees.\n";
    return 0;
}
