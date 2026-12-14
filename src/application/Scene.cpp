#include "application/Scene.hpp"
#include "application/Light.hpp"
#include "renderer/Assets.hpp"
#include <limits>
#include <cmath>
#include <utility>

Scene::Scene(std::vector<RenderObject> objects)
    : renderObjects_(std::move(objects)), selectedObject_(0)
{
    for (std::size_t i = 0; i < renderObjects_.size(); ++i) {
        if (renderObjects_[i].selectable) {
            selectedObject_ = static_cast<std::uint32_t>(i);
            break;
        }
    }
}

void Scene::rotateSelected(const glm::vec2& deltaRadians)
{
    if (selectedObject_ >= renderObjects_.size() || !renderObjects_[selectedObject_].selectable) return;
    renderObjects_[selectedObject_].transform.rotation.x += deltaRadians.x;
    renderObjects_[selectedObject_].transform.rotation.y += deltaRadians.y;
}

void Scene::selectNext()
{
    for (std::uint32_t step = 1; step <= renderObjects_.size(); ++step) {
        const auto next = (selectedObject_ + step) % renderObjects_.size();
        if (renderObjects_[next].selectable) { selectedObject_ = next; break; }
    }
}

void Scene::selectPrevious()
{
    for (std::uint32_t step = 1; step <= renderObjects_.size(); ++step) {
        const auto next = (selectedObject_ + renderObjects_.size() - step) % renderObjects_.size();
        if (renderObjects_[next].selectable) { selectedObject_ = next; break; }
    }
}

std::optional<uint32_t> Scene::pickObject(const glm::vec3& rayOrigin, const glm::vec3& rayDirection, const Assets& assets) const
{
    std::optional<uint32_t> closest;
    float closestDistance = std::numeric_limits<float>::infinity();
    if (glm::dot(rayDirection, rayDirection) == 0.0f) return std::nullopt;
    for (uint32_t i = 0; i < renderObjects_.size(); ++i) {
        const auto& object = renderObjects_[i];
        if (!object.selectable || object.transform.scale.x == 0.0f ||
            object.transform.scale.y == 0.0f || object.transform.scale.z == 0.0f) continue;
        const glm::mat4 model = object.transform.matrix();
        const glm::mat4 inverseModel = glm::inverse(model);
        const glm::vec3 localOrigin(inverseModel * glm::vec4(rayOrigin, 1.0f));
        // Do not normalize: preserve the world ray parameter across different scales.
        const glm::vec3 localDirection(inverseModel * glm::vec4(rayDirection, 0.0f));
        const auto& bounds = assets.mesh(object.mesh).range.boundingBox;
        const auto hit = bounds.intersectRay(localOrigin, localDirection);
        if (hit && *hit < closestDistance) {
            closestDistance = *hit;
            closest = i;
        }
    }
    return closest;
}

void Scene::selectObject(uint32_t index)
{
    if (index < renderObjects_.size() && renderObjects_[index].selectable) selectedObject_ = index;
}

std::uint32_t Scene::selectedObject() const
{
    return selectedObject_;
}


BoundingBox Scene::bounds(const Assets& assets) const {
    BoundingBox result{glm::vec3(std::numeric_limits<float>::infinity()),
                       glm::vec3(-std::numeric_limits<float>::infinity())};
    bool found = false;
    for (const auto& object : renderObjects_) {
        if (!object.selectable) continue;
        const auto& box = assets.mesh(object.mesh).range.boundingBox;
        const auto matrix = object.transform.matrix();
        for (int corner = 0; corner < 8; ++corner) {
            const glm::vec3 point{corner & 1 ? box.max.x : box.min.x,
                                  corner & 2 ? box.max.y : box.min.y,
                                  corner & 4 ? box.max.z : box.min.z};
            const auto world = glm::vec3(matrix * glm::vec4(point, 1));
            result.min = glm::min(result.min, world);
            result.max = glm::max(result.max, world);
            found = true;
        }
    }
    return found ? result : BoundingBox{glm::vec3(-1), glm::vec3(1)};
}
