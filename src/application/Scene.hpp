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
    std::span<const RenderObject> renderObjects() const { return renderObjects_; }
    RenderObject& renderObject(std::size_t index) { return renderObjects_.at(index); }
    DebugMode debugMode() const { return debugMode_; }
    void setDebugMode(DebugMode mode) { debugMode_ = mode; }
    SpotLight& light() { return lights_[0]; }
    std::vector<SpotLight> lights() { return std::vector<SpotLight>(lights_.begin(), lights_.end()); }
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
    OrbitCamera camera_;
    std::vector<RenderObject> renderObjects_{};
    std::array<SpotLight, 1> lights_;
    std::uint32_t selectedObject_{1};
    DebugMode debugMode_{DebugMode::Lit};
};
