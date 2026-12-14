#pragma once
#include "renderer/GPUData.hpp"
#include <vector>
class Scene;
class Assets;
// CPU scene to renderer ABI conversion lives at the rendering boundary.
FrameData makeFrameData(const Scene& scene, float aspectRatio);
std::vector<GPUObject> makeGPUObjects(const Scene& scene, const glm::mat4& view);
std::vector<GPUMaterial> makeGPUMaterials(const Assets& assets);
