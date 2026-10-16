#pragma once

#include <filesystem>
#include <vector>

#include "Assets.hpp"
#include "SceneObject.hpp"

class GltfLoader {
public:
    std::vector<RenderObject> load(
        const std::filesystem::path& path,
        Assets& assets);
};