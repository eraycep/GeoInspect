#pragma once

#include <filesystem>
#include <vector>

#include "renderer/Assets.hpp"
#include "application/SceneObject.hpp"
#include "geometry/mesh/GeometryStore.hpp"

class GltfLoader {
public:
    std::vector<RenderObject> load(
        const std::filesystem::path& path,
        GeometryStore& geometryStore,
        Assets& assets);
};
