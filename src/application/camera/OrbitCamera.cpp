#include "application/camera/OrbitCamera.hpp"
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace {
bool finite(glm::vec3 value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}
}
glm::vec3 OrbitCamera::position() const {
    return target_ + distance_ * glm::vec3(std::sin(yaw_) * std::cos(pitch_),
        std::sin(pitch_), std::cos(yaw_) * std::cos(pitch_));
}
glm::mat4 OrbitCamera::view() const {
    return glm::lookAt(position(), target_, glm::vec3(0, 1, 0));
}
glm::mat4 OrbitCamera::projection(float aspect) const {
    if (!std::isfinite(aspect) || aspect <= 0) throw std::invalid_argument("Invalid camera aspect ratio");
    const float nearPlane = std::max(radius_ * 0.0001f, distance_ - radius_ * 2.0f);
    const float farPlane = std::max(nearPlane * 2, distance_ + radius_ * 4.0f);
    return glm::perspectiveRH_ZO(fieldOfView, aspect, nearPlane, farPlane);
}
void OrbitCamera::orbit(glm::vec2 delta) {
    if (!std::isfinite(delta.x) || !std::isfinite(delta.y)) return;
    yaw_ = std::remainder(yaw_ + delta.x, 6.283185307f);
    pitch_ = std::clamp(pitch_ + delta.y, -1.553343f, 1.553343f);
}
void OrbitCamera::pan(glm::vec2 delta, float viewportHeight) {
    if (viewportHeight <= 0 || !std::isfinite(viewportHeight) ||
        !std::isfinite(delta.x) || !std::isfinite(delta.y)) return;
    const auto forward = glm::normalize(target_ - position());
    const auto right = glm::normalize(glm::cross(forward, glm::vec3(0,1,0)));
    const auto vertical = glm::cross(right, forward);
    const float perPixel = 2 * distance_ * std::tan(fieldOfView * 0.5f) / viewportHeight;
    // Projection uses a positive Vulkan viewport: +view Y points down on screen.
    target_ -= (right * delta.x + vertical * delta.y) * perPixel;
}
void OrbitCamera::zoom(float steps) {
    if (!std::isfinite(steps)) return;
    distance_ = std::clamp(distance_ * std::exp(-std::clamp(steps, -20.0f, 20.0f) * 0.12f),
        radius_ * 0.01f, radius_ * 1000.0f);
}
void OrbitCamera::frame(const BoundingBox& bounds, float aspect) {
    if (!finite(bounds.min) || !finite(bounds.max) || glm::any(glm::greaterThan(bounds.min, bounds.max)) ||
        !std::isfinite(aspect) || aspect <= 0) throw std::invalid_argument("Invalid camera bounds");
    target_ = bounds.min * 0.5f + bounds.max * 0.5f;
    radius_ = std::max(glm::length((bounds.max - bounds.min) * 0.5f), 0.0001f);
    if (!std::isfinite(radius_)) throw std::invalid_argument("Camera bounds too large");
    const float halfAngle = std::min(fieldOfView * 0.5f, std::atan(std::tan(fieldOfView * 0.5f) * aspect));
    distance_ = radius_ * 1.15f / std::sin(halfAngle);
}
