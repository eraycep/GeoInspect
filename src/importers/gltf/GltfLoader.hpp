#pragma once

#include <filesystem>
#include <vector>

#include "renderer/Assets.hpp"
#include "application/SceneObject.hpp"

class GltfLoader {
public:
    std::vector<RenderObject> load(
        const std::filesystem::path& path,
        Assets& assets);
};
