#include "world/voxel_chunk.hpp"

#include <array>
#include <cstdint>

namespace voxelize::world {
namespace {

enum class Face : std::size_t {
    Front,
    Back,
    Right,
    Left,
    Top,
    Bottom,
};

using Quad = std::array<std::array<float, 3>, 4>;

constexpr std::array<Face, 6> kFaces{
    Face::Front,
    Face::Back,
    Face::Right,
    Face::Left,
    Face::Top,
    Face::Bottom,
};

constexpr std::array<std::array<int, 3>, 6> kNeighborOffsets{{
    {{0, 0, 1}},
    {{0, 0, -1}},
    {{1, 0, 0}},
    {{-1, 0, 0}},
    {{0, 1, 0}},
    {{0, -1, 0}},
}};

VoxelType NeighborBlock(
    const VoxelChunk& chunk,
    const VoxelChunkNeighbors& neighbors,
    int x,
    int y,
    int z) noexcept {
    if (x < 0) {
        return neighbors.negative_x != nullptr
            ? neighbors.negative_x->GetBlock(static_cast<int>(VoxelChunk::kSize) - 1, y, z)
            : VoxelType::Air;
    }
    if (x >= static_cast<int>(VoxelChunk::kSize)) {
        return neighbors.positive_x != nullptr
            ? neighbors.positive_x->GetBlock(0, y, z)
            : VoxelType::Air;
    }
    if (y < 0) {
        return neighbors.negative_y != nullptr
            ? neighbors.negative_y->GetBlock(x, static_cast<int>(VoxelChunk::kSize) - 1, z)
            : VoxelType::Air;
    }
    if (y >= static_cast<int>(VoxelChunk::kSize)) {
        return neighbors.positive_y != nullptr
            ? neighbors.positive_y->GetBlock(x, 0, z)
            : VoxelType::Air;
    }
    if (z < 0) {
        return neighbors.negative_z != nullptr
            ? neighbors.negative_z->GetBlock(x, y, static_cast<int>(VoxelChunk::kSize) - 1)
            : VoxelType::Air;
    }
    if (z >= static_cast<int>(VoxelChunk::kSize)) {
        return neighbors.positive_z != nullptr
            ? neighbors.positive_z->GetBlock(x, y, 0)
            : VoxelType::Air;
    }
    return chunk.GetBlock(x, y, z);
}

constexpr std::uint32_t MaterialFor(VoxelType type, Face face) noexcept {
    if (type == VoxelType::Grass) {
        if (face == Face::Top) {
            return 0;
        }
        if (face != Face::Bottom) {
            return 1;
        }
        return 2;
    }
    if (type == VoxelType::Dirt) {
        return 2;
    }
    return 3;
}

constexpr std::array<float, 3> NormalFor(Face face) noexcept {
    switch (face) {
    case Face::Front: return {0.0F, 0.0F, 1.0F};
    case Face::Back: return {0.0F, 0.0F, -1.0F};
    case Face::Right: return {1.0F, 0.0F, 0.0F};
    case Face::Left: return {-1.0F, 0.0F, 0.0F};
    case Face::Top: return {0.0F, 1.0F, 0.0F};
    case Face::Bottom: return {0.0F, -1.0F, 0.0F};
    }
    return {};
}

Quad FaceVertices(Face face, float x0, float x1, float y0, float y1, float z0, float z1) noexcept {
    switch (face) {
    case Face::Front:
        return Quad{{{x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1}}};
    case Face::Back:
        return Quad{{{x1, y0, z0}, {x0, y0, z0}, {x0, y1, z0}, {x1, y1, z0}}};
    case Face::Right:
        return Quad{{{x1, y0, z1}, {x1, y0, z0}, {x1, y1, z0}, {x1, y1, z1}}};
    case Face::Left:
        return Quad{{{x0, y0, z0}, {x0, y0, z1}, {x0, y1, z1}, {x0, y1, z0}}};
    case Face::Top:
        return Quad{{{x0, y1, z1}, {x1, y1, z1}, {x1, y1, z0}, {x0, y1, z0}}};
    case Face::Bottom:
        return Quad{{{x0, y0, z0}, {x1, y0, z0}, {x1, y0, z1}, {x0, y0, z1}}};
    }
    return {};
}

void AppendFace(geometry::MeshData& mesh, Face face, VoxelType type, const Quad& corners) {
    const auto base_index = static_cast<std::uint32_t>(mesh.vertices.size());
    constexpr std::array<std::array<float, 2>, 4> uv_coordinates{{
        {{0.0F, 0.0F}}, {{1.0F, 0.0F}}, {{1.0F, 1.0F}}, {{0.0F, 1.0F}},
    }};
    constexpr std::array<float, 3> white{1.0F, 1.0F, 1.0F};
    const auto normal = NormalFor(face);
    const std::uint32_t material_id = MaterialFor(type, face);
    for (std::size_t vertex_index = 0; vertex_index < corners.size(); ++vertex_index) {
        geometry::MeshVertex vertex{};
        for (std::size_t axis = 0; axis < 3; ++axis) {
            vertex.position[axis] = corners[vertex_index][axis];
            vertex.color[axis] = white[axis];
            vertex.normal[axis] = normal[axis];
        }
        vertex.uv[0] = uv_coordinates[vertex_index][0];
        vertex.uv[1] = uv_coordinates[vertex_index][1];
        vertex.material_id = material_id;
        mesh.vertices.push_back(vertex);
    }
    mesh.indices.insert(
        mesh.indices.end(),
        {base_index, base_index + 1, base_index + 2,
         base_index, base_index + 2, base_index + 3});
}

} // namespace

bool VoxelChunk::SetBlock(int x, int y, int z, VoxelType type) noexcept {
    if (x < 0 || y < 0 || z < 0 ||
        x >= static_cast<int>(kSize) ||
        y >= static_cast<int>(kSize) ||
        z >= static_cast<int>(kSize) ||
        static_cast<std::uint8_t>(type) > static_cast<std::uint8_t>(VoxelType::Stone)) {
        return false;
    }
    blocks_[Index(static_cast<std::size_t>(x), static_cast<std::size_t>(y), static_cast<std::size_t>(z))] = type;
    return true;
}

VoxelType VoxelChunk::GetBlock(int x, int y, int z) const noexcept {
    if (x < 0 || y < 0 || z < 0 ||
        x >= static_cast<int>(kSize) ||
        y >= static_cast<int>(kSize) ||
        z >= static_cast<int>(kSize)) {
        return VoxelType::Air;
    }
    return blocks_[Index(static_cast<std::size_t>(x), static_cast<std::size_t>(y), static_cast<std::size_t>(z))];
}

geometry::MeshData VoxelChunk::BuildMesh(
    ChunkCoordinate coordinate,
    const VoxelChunkNeighbors& neighbors) const {
    std::size_t visible_face_count = 0;
    for (int y = 0; y < static_cast<int>(kSize); ++y) {
        for (int z = 0; z < static_cast<int>(kSize); ++z) {
            for (int x = 0; x < static_cast<int>(kSize); ++x) {
                if (GetBlock(x, y, z) == VoxelType::Air) {
                    continue;
                }
                for (const auto& offset : kNeighborOffsets) {
                    if (NeighborBlock(
                            *this,
                            neighbors,
                            x + offset[0],
                            y + offset[1],
                            z + offset[2]) == VoxelType::Air) {
                        ++visible_face_count;
                    }
                }
            }
        }
    }

    geometry::MeshData mesh;
    mesh.vertices.reserve(visible_face_count * 4);
    mesh.indices.reserve(visible_face_count * 6);
    for (int y = 0; y < static_cast<int>(kSize); ++y) {
        for (int z = 0; z < static_cast<int>(kSize); ++z) {
            for (int x = 0; x < static_cast<int>(kSize); ++x) {
                const VoxelType type = GetBlock(x, y, z);
                if (type == VoxelType::Air) {
                    continue;
                }
                const float x0 = static_cast<float>(coordinate.x) * static_cast<float>(kSize) + static_cast<float>(x);
                const float x1 = x0 + 1.0F;
                const float y0 = static_cast<float>(coordinate.y) * static_cast<float>(kSize) + static_cast<float>(y);
                const float y1 = y0 + 1.0F;
                const float z0 = static_cast<float>(coordinate.z) * static_cast<float>(kSize) + static_cast<float>(z);
                const float z1 = z0 + 1.0F;
                for (std::size_t face_index = 0; face_index < kFaces.size(); ++face_index) {
                    const auto& offset = kNeighborOffsets[face_index];
                    if (NeighborBlock(
                            *this,
                            neighbors,
                            x + offset[0],
                            y + offset[1],
                            z + offset[2]) != VoxelType::Air) {
                        continue;
                    }
                    const Face face = kFaces[face_index];
                    AppendFace(mesh, face, type, FaceVertices(face, x0, x1, y0, y1, z0, z1));
                }
            }
        }
    }
    return mesh;
}

VoxelChunk VoxelChunk::CreateDemoTerrain(ChunkCoordinate coordinate) {
    VoxelChunk chunk;
    const auto chunk_x = static_cast<std::uint32_t>(coordinate.x);
    const auto chunk_z = static_cast<std::uint32_t>(coordinate.z);
    for (int z = 0; z < static_cast<int>(kSize); ++z) {
        for (int x = 0; x < static_cast<int>(kSize); ++x) {
            const std::uint32_t world_x = chunk_x * static_cast<std::uint32_t>(kSize) + static_cast<std::uint32_t>(x);
            const std::uint32_t world_z = chunk_z * static_cast<std::uint32_t>(kSize) + static_cast<std::uint32_t>(z);
            const int height = 3 + static_cast<int>(
                (world_x * 13U + world_z * 7U + (world_x * world_z) % 5U) % 5U);
            for (int y = 0; y < height; ++y) {
                const auto world_y =
                    static_cast<std::int64_t>(coordinate.y) * static_cast<std::int64_t>(kSize) + y;
                if (world_y < 0 || world_y >= height) {
                    continue;
                }
                const VoxelType type = y == height - 1
                    ? VoxelType::Grass
                    : (y >= height - 3 ? VoxelType::Dirt : VoxelType::Stone);
                (void)chunk.SetBlock(x, y, z, type);
            }
        }
    }
    return chunk;
}

} // namespace voxelize::world
