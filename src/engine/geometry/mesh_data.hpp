#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace voxelize::geometry {

struct MeshVertex final {
    float position[3]{};
    float color[3]{};
};

struct MeshData final {
    std::vector<MeshVertex> vertices;
    std::vector<std::uint32_t> indices;
};

[[nodiscard]] inline bool IsValidTriangleMesh(const MeshData& mesh) noexcept {
    if (mesh.vertices.empty() || mesh.indices.empty() ||
        mesh.indices.size() % 3 != 0 ||
        mesh.vertices.size() > std::numeric_limits<std::uint32_t>::max() ||
        mesh.indices.size() > std::numeric_limits<std::uint32_t>::max()) {
        return false;
    }

    for (const MeshVertex& vertex : mesh.vertices) {
        for (const float value : vertex.position) {
            if (!std::isfinite(value)) {
                return false;
            }
        }
        for (const float value : vertex.color) {
            if (!std::isfinite(value)) {
                return false;
            }
        }
    }
    for (const std::uint32_t index : mesh.indices) {
        if (index >= mesh.vertices.size()) {
            return false;
        }
    }
    return true;
}

} // namespace voxelize::geometry
