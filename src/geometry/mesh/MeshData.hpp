#pragma once
#include "geometry/mesh/BoundingBox.hpp"
#include <cstdint>
#include <vector>

// CPU geometry: no graphics API types. Source coordinates and scale are preserved.
struct MeshVertex {
    glm::vec3 position{};
    glm::vec3 normal{};
    glm::vec2 uv{};
};

struct MeshData {
    std::vector<MeshVertex> vertices;
    std::vector<std::uint32_t> indices;
    BoundingBox boundingBox{};
};
