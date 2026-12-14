#pragma once
#include "geometry/mesh/MeshData.hpp"
#include <filesystem>
#include <span>

// STL carries no reliable units, materials, or up-axis metadata.
// Preserve coordinates, derive face normals from winding, and keep triangle corners separate.
class StlLoader {
public:
    static MeshData load(const std::filesystem::path& path);
    static MeshData parse(std::span<const std::uint8_t> bytes);
};
