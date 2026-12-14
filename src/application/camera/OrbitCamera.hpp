#pragma once
#include "geometry/mesh/BoundingBox.hpp"
#include <glm/glm.hpp>

// Independent of input devices and Vulkan. Angles are radians, pan deltas are pixels.
class OrbitCamera {
public:
    glm::vec3 position() const;
    glm::mat4 view() const;
    glm::mat4 projection(float aspect) const;
    void orbit(glm::vec2 deltaRadians);
    void pan(glm::vec2 deltaPixels, float viewportHeight);
    void zoom(float wheelSteps);
    void frame(const BoundingBox& bounds, float aspect);
    glm::vec3 target() const { return target_; }
    float distance() const { return distance_; }
private:
    glm::vec3 target_{0.0f};
    float yaw_{0.0f};
    float pitch_{0.0f};
    float distance_{6.0f};
    float radius_{1.0f};
    static constexpr float fieldOfView = 0.7853981634f;
};
