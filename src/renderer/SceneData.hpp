#pragma once
#include "renderer/GPUData.hpp"
#include <span>
class Scene;
class Assets;
// CPU scene to renderer ABI conversion lives at the rendering boundary.
// Writers fill `out` front to back without reading it, so it may be write-combined mapped memory.
FrameData makeFrameData(const Scene& scene, float aspectRatio);
// `out` must hold scene.renderObjects().size() elements.
void writeGPUObjects(const Scene& scene, const glm::mat4& view, std::span<GPUObject> out);
// `out` must hold assets.materials().size() elements.
void writeGPUMaterials(const Assets& assets, std::span<GPUMaterial> out);
