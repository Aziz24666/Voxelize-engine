#include "gameplay/entity_world.hpp"

#include <flecs.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace voxelize::gameplay {
namespace {

constexpr std::array<std::byte, 4> kSnapshotMagic{
    static_cast<std::byte>('V'),
    static_cast<std::byte>('Z'),
    static_cast<std::byte>('E'),
    static_cast<std::byte>('C')};
constexpr std::uint8_t kHasTransform = 0x01;
constexpr std::uint8_t kHasVelocity = 0x02;
constexpr std::uint8_t kKnownComponentFlags = kHasTransform | kHasVelocity;

struct SnapshotRecord final {
    PersistentEntityId id;
    std::optional<Transform> transform;
    std::optional<Velocity> velocity;
};

template <typename Integer>
void AppendInteger(std::vector<std::byte>& output, Integer value) {
    static_assert(std::is_unsigned_v<Integer>);
    for (std::size_t i = 0; i < sizeof(Integer); ++i) {
        const auto byte = static_cast<std::uint8_t>(value & static_cast<Integer>(0xff));
        output.push_back(static_cast<std::byte>(byte));
        value >>= 8;
    }
}

void AppendFloat(std::vector<std::byte>& output, float value) {
    AppendInteger(output, std::bit_cast<std::uint32_t>(value));
}

template <typename Integer>
bool ReadInteger(std::span<const std::byte> input, std::size_t& offset, Integer& value) noexcept {
    static_assert(std::is_unsigned_v<Integer>);
    if (input.size() - offset < sizeof(Integer)) {
        return false;
    }
    value = 0;
    for (std::size_t i = 0; i < sizeof(Integer); ++i) {
        value |= static_cast<Integer>(std::to_integer<std::uint8_t>(input[offset++])) << (i * 8);
    }
    return true;
}

bool ReadFloat(std::span<const std::byte> input, std::size_t& offset, float& value) noexcept {
    std::uint32_t bits = 0;
    if (!ReadInteger(input, offset, bits)) {
        return false;
    }
    value = std::bit_cast<float>(bits);
    return std::isfinite(value);
}

core::Status ReadSnapshot(
    std::span<const std::byte> bytes,
    std::vector<SnapshotRecord>& records,
    std::uint64_t& next_persistent_id) {
    constexpr std::size_t kHeaderBytes = 20;
    if (bytes.size() < kHeaderBytes || !std::equal(kSnapshotMagic.begin(), kSnapshotMagic.end(), bytes.begin())) {
        return core::Status::Error(core::StatusCode::InvalidArgument, "Invalid entity snapshot header.");
    }

    std::size_t offset = kSnapshotMagic.size();
    std::uint32_t version = 0;
    std::uint32_t count = 0;
    if (!ReadInteger(bytes, offset, version) ||
        !ReadInteger(bytes, offset, next_persistent_id) ||
        !ReadInteger(bytes, offset, count)) {
        return core::Status::Error(core::StatusCode::InvalidArgument, "Truncated entity snapshot header.");
    }
    if (version != EntityWorld::kSnapshotVersion) {
        return core::Status::Error(core::StatusCode::InvalidArgument, "Unsupported entity snapshot version.");
    }
    if (count > (bytes.size() - offset) / 9) {
        return core::Status::Error(core::StatusCode::InvalidArgument, "Entity snapshot count exceeds its payload.");
    }

    records.clear();
    records.reserve(count);
    std::unordered_set<std::uint64_t> seen_ids;
    seen_ids.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        SnapshotRecord record;
        std::uint8_t flags = 0;
        if (!ReadInteger(bytes, offset, record.id.value) || !ReadInteger(bytes, offset, flags)) {
            return core::Status::Error(core::StatusCode::InvalidArgument, "Truncated entity snapshot record.");
        }
        if (record.id.value == 0 || record.id.value >= next_persistent_id ||
            (flags & ~kKnownComponentFlags) != 0 || !seen_ids.insert(record.id.value).second) {
            return core::Status::Error(core::StatusCode::InvalidArgument, "Invalid or duplicate entity snapshot record.");
        }

        if ((flags & kHasTransform) != 0) {
            Transform transform;
            if (!ReadFloat(bytes, offset, transform.x) ||
                !ReadFloat(bytes, offset, transform.y) ||
                !ReadFloat(bytes, offset, transform.z)) {
                return core::Status::Error(core::StatusCode::InvalidArgument, "Invalid transform in entity snapshot.");
            }
            record.transform = transform;
        }
        if ((flags & kHasVelocity) != 0) {
            Velocity velocity;
            if (!ReadFloat(bytes, offset, velocity.x) ||
                !ReadFloat(bytes, offset, velocity.y) ||
                !ReadFloat(bytes, offset, velocity.z)) {
                return core::Status::Error(core::StatusCode::InvalidArgument, "Invalid velocity in entity snapshot.");
            }
            record.velocity = velocity;
        }
        records.push_back(record);
    }
    if (offset != bytes.size()) {
        return core::Status::Error(core::StatusCode::InvalidArgument, "Entity snapshot has trailing data.");
    }
    if (next_persistent_id == 0) {
        return core::Status::Error(core::StatusCode::InvalidArgument, "Invalid next persistent entity ID.");
    }
    return core::Status::Ok();
}

} // namespace

struct EntityWorld::Impl final {
    static std::uint64_t AllocateWorldIdentifier() noexcept {
        static std::atomic<std::uint64_t> next_identifier{1};
        std::uint64_t candidate = next_identifier.load(std::memory_order_relaxed);
        while (candidate != std::numeric_limits<std::uint64_t>::max()) {
            if (next_identifier.compare_exchange_weak(
                    candidate,
                    candidate + 1,
                    std::memory_order_relaxed,
                    std::memory_order_relaxed)) {
                return candidate;
            }
        }
        return 0;
    }

    struct Slot final {
        std::optional<flecs::entity> backend_entity;
        std::uint64_t persistent_id{};
        std::uint32_t generation{1};
        bool alive{};
        bool retired{};
    };

    const std::uint64_t world_identifier{AllocateWorldIdentifier()};
    flecs::world world;
    std::vector<Slot> slots;
    std::vector<std::uint32_t> free_slots;
    std::unordered_map<std::uint64_t, std::uint32_t> persistent_to_slot;
    std::uint64_t next_persistent_id{1};
    std::size_t entity_count{};

    [[nodiscard]] EntityHandle CreateWithId(std::uint64_t persistent_id) {
        if (world_identifier == 0 || persistent_id == 0 ||
            persistent_id == std::numeric_limits<std::uint64_t>::max()) {
            return {};
        }

        std::uint32_t index = 0;
        if (!free_slots.empty()) {
            index = free_slots.back();
            free_slots.pop_back();
        } else {
            if (slots.size() >= EntityHandle::kInvalidIndex) {
                return {};
            }
            index = static_cast<std::uint32_t>(slots.size());
            slots.emplace_back();
        }

        Slot& slot = slots[index];
        slot.backend_entity.emplace(world.entity());
        slot.persistent_id = persistent_id;
        slot.alive = true;
        persistent_to_slot.emplace(persistent_id, index);
        ++entity_count;
        return {world_identifier, index, slot.generation};
    }

    void ResetEntities() {
        persistent_to_slot.clear();
        free_slots.clear();
        entity_count = 0;
        for (std::uint32_t i = 0; i < slots.size(); ++i) {
            Slot& slot = slots[i];
            if (slot.alive) {
                slot.backend_entity->destruct();
                slot.backend_entity.reset();
                slot.alive = false;
                slot.persistent_id = 0;
                if (slot.generation != std::numeric_limits<std::uint32_t>::max()) {
                    ++slot.generation;
                } else {
                    slot.retired = true;
                }
            }
            if (!slot.retired) {
                free_slots.push_back(i);
            }
        }
    }

    [[nodiscard]] Slot* GetSlot(EntityHandle entity) noexcept {
        if (!entity.IsValid() || entity.world_identifier != world_identifier || entity.index >= slots.size()) {
            return nullptr;
        }
        Slot& slot = slots[entity.index];
        return slot.alive && slot.generation == entity.generation ? &slot : nullptr;
    }

    [[nodiscard]] const Slot* GetSlot(EntityHandle entity) const noexcept {
        if (!entity.IsValid() || entity.world_identifier != world_identifier || entity.index >= slots.size()) {
            return nullptr;
        }
        const Slot& slot = slots[entity.index];
        return slot.alive && slot.generation == entity.generation ? &slot : nullptr;
    }
};

EntityWorld::EntityWorld() : impl_(std::make_unique<Impl>()) {}
EntityWorld::~EntityWorld() = default;
EntityWorld::EntityWorld(EntityWorld&&) noexcept = default;
EntityWorld& EntityWorld::operator=(EntityWorld&&) noexcept = default;

EntityHandle EntityWorld::CreateEntity() {
    if (impl_ == nullptr || impl_->next_persistent_id == std::numeric_limits<std::uint64_t>::max()) {
        return {};
    }
    const std::uint64_t id = impl_->next_persistent_id++;
    return impl_->CreateWithId(id);
}

bool EntityWorld::DestroyEntity(EntityHandle entity) {
    if (impl_ == nullptr) {
        return false;
    }
    Impl::Slot* slot = impl_->GetSlot(entity);
    if (slot == nullptr) {
        return false;
    }

    slot->backend_entity->destruct();
    slot->backend_entity.reset();
    slot->alive = false;
    impl_->persistent_to_slot.erase(slot->persistent_id);
    slot->persistent_id = 0;
    --impl_->entity_count;
    if (slot->generation == std::numeric_limits<std::uint32_t>::max()) {
        slot->retired = true;
    } else {
        ++slot->generation;
        impl_->free_slots.push_back(entity.index);
    }
    return true;
}

bool EntityWorld::IsAlive(EntityHandle entity) const noexcept {
    return impl_ != nullptr && impl_->GetSlot(entity) != nullptr;
}

std::size_t EntityWorld::EntityCount() const noexcept {
    return impl_ == nullptr ? 0 : impl_->entity_count;
}

std::optional<PersistentEntityId> EntityWorld::GetPersistentId(EntityHandle entity) const noexcept {
    const Impl::Slot* slot = impl_ == nullptr ? nullptr : impl_->GetSlot(entity);
    if (slot == nullptr) {
        return std::nullopt;
    }
    return PersistentEntityId{slot->persistent_id};
}

std::optional<EntityHandle> EntityWorld::FindByPersistentId(PersistentEntityId id) const noexcept {
    if (impl_ == nullptr || id.value == 0) {
        return std::nullopt;
    }
    const auto found = impl_->persistent_to_slot.find(id.value);
    if (found == impl_->persistent_to_slot.end()) {
        return std::nullopt;
    }
    const std::uint32_t index = found->second;
    return EntityHandle{impl_->world_identifier, index, impl_->slots[index].generation};
}

bool EntityWorld::SetTransform(EntityHandle entity, Transform transform) {
    if (impl_ == nullptr) {
        return false;
    }
    Impl::Slot* slot = impl_->GetSlot(entity);
    if (slot == nullptr || !std::isfinite(transform.x) || !std::isfinite(transform.y) || !std::isfinite(transform.z)) {
        return false;
    }
    slot->backend_entity->set<Transform>(transform);
    return true;
}

bool EntityWorld::SetVelocity(EntityHandle entity, Velocity velocity) {
    if (impl_ == nullptr) {
        return false;
    }
    Impl::Slot* slot = impl_->GetSlot(entity);
    if (slot == nullptr || !std::isfinite(velocity.x) || !std::isfinite(velocity.y) || !std::isfinite(velocity.z)) {
        return false;
    }
    slot->backend_entity->set<Velocity>(velocity);
    return true;
}

std::optional<Transform> EntityWorld::GetTransform(EntityHandle entity) const {
    const Impl::Slot* slot = impl_ == nullptr ? nullptr : impl_->GetSlot(entity);
    if (slot == nullptr) {
        return std::nullopt;
    }
    if (!slot->backend_entity->has<Transform>()) {
        return std::nullopt;
    }
    return slot->backend_entity->get<Transform>();
}

std::optional<Velocity> EntityWorld::GetVelocity(EntityHandle entity) const {
    const Impl::Slot* slot = impl_ == nullptr ? nullptr : impl_->GetSlot(entity);
    if (slot == nullptr) {
        return std::nullopt;
    }
    if (!slot->backend_entity->has<Velocity>()) {
        return std::nullopt;
    }
    return slot->backend_entity->get<Velocity>();
}

core::Status EntityWorld::Update(float delta_seconds) {
    if (impl_ == nullptr) {
        return core::Status::Error(core::StatusCode::RuntimeError, "Entity world is moved from.");
    }
    if (!std::isfinite(delta_seconds) || delta_seconds < 0.0f) {
        return core::Status::Error(core::StatusCode::InvalidArgument, "Entity update delta must be finite and non-negative.");
    }
    impl_->world.each([delta_seconds](Transform& transform, const Velocity& velocity) {
        transform.x += velocity.x * delta_seconds;
        transform.y += velocity.y * delta_seconds;
        transform.z += velocity.z * delta_seconds;
    });
    return core::Status::Ok();
}

std::vector<std::byte> EntityWorld::SaveSnapshot() const {
    std::vector<std::byte> bytes;
    if (impl_ == nullptr) {
        return bytes;
    }
    bytes.reserve(20 + impl_->entity_count * 34);
    bytes.insert(bytes.end(), kSnapshotMagic.begin(), kSnapshotMagic.end());
    AppendInteger(bytes, kSnapshotVersion);
    AppendInteger(bytes, impl_->next_persistent_id);
    AppendInteger(bytes, static_cast<std::uint32_t>(impl_->entity_count));

    std::vector<SnapshotRecord> records;
    records.reserve(impl_->entity_count);
    for (const Impl::Slot& slot : impl_->slots) {
        if (!slot.alive) {
            continue;
        }
        SnapshotRecord record{PersistentEntityId{slot.persistent_id}, std::nullopt, std::nullopt};
        if (slot.backend_entity->has<Transform>()) {
            record.transform = slot.backend_entity->get<Transform>();
        }
        if (slot.backend_entity->has<Velocity>()) {
            record.velocity = slot.backend_entity->get<Velocity>();
        }
        records.push_back(record);
    }
    std::sort(records.begin(), records.end(), [](const SnapshotRecord& left, const SnapshotRecord& right) {
        return left.id.value < right.id.value;
    });

    for (const SnapshotRecord& record : records) {
        AppendInteger(bytes, record.id.value);
        const std::uint8_t flags =
            (record.transform.has_value() ? kHasTransform : 0) |
            (record.velocity.has_value() ? kHasVelocity : 0);
        bytes.push_back(static_cast<std::byte>(flags));
        if (record.transform) {
            AppendFloat(bytes, record.transform->x);
            AppendFloat(bytes, record.transform->y);
            AppendFloat(bytes, record.transform->z);
        }
        if (record.velocity) {
            AppendFloat(bytes, record.velocity->x);
            AppendFloat(bytes, record.velocity->y);
            AppendFloat(bytes, record.velocity->z);
        }
    }
    return bytes;
}

core::Status EntityWorld::LoadSnapshot(std::span<const std::byte> bytes) {
    if (impl_ == nullptr) {
        return core::Status::Error(core::StatusCode::RuntimeError, "Entity world is moved from.");
    }

    std::vector<SnapshotRecord> records;
    std::uint64_t next_persistent_id = 0;
    const core::Status parsed = ReadSnapshot(bytes, records, next_persistent_id);
    if (!parsed) {
        return parsed;
    }

    impl_->ResetEntities();
    for (const SnapshotRecord& record : records) {
        const EntityHandle entity = impl_->CreateWithId(record.id.value);
        if (!entity.IsValid()) {
            return core::Status::Error(core::StatusCode::RuntimeError, "Unable to restore entity snapshot.");
        }
        if (record.transform) {
            (void)SetTransform(entity, *record.transform);
        }
        if (record.velocity) {
            (void)SetVelocity(entity, *record.velocity);
        }
    }
    impl_->next_persistent_id = next_persistent_id;
    return core::Status::Ok();
}

} // namespace voxelize::gameplay
