#pragma once

#include "geometry/mesh/MeshData.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <cstdint>
#include <vector>
#include <limits>

using GeometryHandle = std::uint32_t;
inline constexpr GeometryHandle invalidGeometry = std::numeric_limits<GeometryHandle>::max();

class GeometryStore {
public:
    GeometryHandle add(MeshData mesh);
    const MeshData& mesh(GeometryHandle handle) const;

private:
    std::vector<MeshData> meshes;
};