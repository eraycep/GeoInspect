#pragma once

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include "application/Light.hpp"
#include "application/SceneObject.hpp"
#include "application/camera/OrbitCamera.hpp"

#include <span>
#include <vector>
#include <array>
#include <cstdint>
#include <optional>

class Assets;

// CPU scene state, independent of SDL and Vulkan resource management.
class Scene {
public:
    // Values match the debug branches in renderer/shaders/shader.slang.
    enum class DebugMode : std::uint32_t { Lit = 0, Normals = 1, ShadowVisibility = 2, ShadowDepth = 3 };

    explicit Scene(std::vector<RenderObject> objects);
    std::size_t objectCount() const { return meshes_.size(); }
    std::span<const MeshHandle> meshes() const { return meshes_; }
    std::span<const MaterialHandle> materials() const { return materials_; }
    const Transform& transform(std::size_t i) const { return transforms_.at(i); }
    void setTransform(std::size_t i, const Transform& transform);
    DebugMode debugMode() const { return debugMode_; }
    void setDebugMode(DebugMode mode) { debugMode_ = mode; }
    SpotLight& light() { return lights_[0]; }
    std::span<const SpotLight> lights() const { return lights_; }
    void rotateSelected(const glm::vec2& deltaRadians);
    void selectNext();
    void selectPrevious();
    void selectObject(uint32_t index);
    std::optional<uint32_t> pickObject(const glm::vec3& rayOrigin, const glm::vec3& rayDirection, const Assets& assets) const;
    std::uint32_t selectedObject() const;
    OrbitCamera& camera() { return camera_; }
    const OrbitCamera& camera() const { return camera_; }
    const SpotLight& light() const { return lights_[0]; }
    BoundingBox bounds(const Assets& assets) const;

private:
    std::vector<MeshHandle> meshes_;
    std::vector<MaterialHandle> materials_;
    std::vector<GeometryHandle> geometries_;
    std::vector<std::uint8_t> selectable_;
    std::vector<Transform> transforms_;

    OrbitCamera camera_;
    std::array<SpotLight, 1> lights_;
    std::uint32_t selectedObject_{1};
    DebugMode debugMode_{DebugMode::Lit};
};
