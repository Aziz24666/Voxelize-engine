#pragma once

#include "core/status.hpp"
#include "gameplay/entity_handle.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace voxelize::gameplay {

class EntityWorld final {
public:
    static constexpr std::uint32_t kSnapshotVersion = 1;

    EntityWorld();
    ~EntityWorld();
    EntityWorld(const EntityWorld&) = delete;
    EntityWorld& operator=(const EntityWorld&) = delete;
    EntityWorld(EntityWorld&&) noexcept;
    EntityWorld& operator=(EntityWorld&&) noexcept;

    [[nodiscard]] EntityHandle CreateEntity();
    [[nodiscard]] bool DestroyEntity(EntityHandle entity);
    [[nodiscard]] bool IsAlive(EntityHandle entity) const noexcept;
    [[nodiscard]] std::size_t EntityCount() const noexcept;

    [[nodiscard]] std::optional<PersistentEntityId> GetPersistentId(
        EntityHandle entity) const noexcept;
    [[nodiscard]] std::optional<EntityHandle> FindByPersistentId(
        PersistentEntityId id) const noexcept;

    [[nodiscard]] bool SetTransform(EntityHandle entity, Transform transform);
    [[nodiscard]] bool SetVelocity(EntityHandle entity, Velocity velocity);
    [[nodiscard]] std::optional<Transform> GetTransform(EntityHandle entity) const;
    [[nodiscard]] std::optional<Velocity> GetVelocity(EntityHandle entity) const;
    [[nodiscard]] core::Status Update(float delta_seconds);

    // Snapshot data uses engine-owned IDs and a versioned, little-endian wire format.
    [[nodiscard]] std::vector<std::byte> SaveSnapshot() const;
    [[nodiscard]] core::Status LoadSnapshot(std::span<const std::byte> bytes);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace voxelize::gameplay
