#include "application/Scene.hpp"
#include "application/Light.hpp"
#include "renderer/Assets.hpp"
#include <cassert>
#include <limits>
#include <cmath>
#include <utility>

Scene::Scene(std::vector<RenderObject> objects)
    : selectedObject_(0)
{
    meshes_.reserve(objects.size());
    materials_.reserve(objects.size());
    geometries_.reserve(objects.size());
    selectable_.reserve(objects.size());
    transforms_.reserve(objects.size());

    for (std::size_t i = 0; i < objects.size(); i++) {
        meshes_.push_back(objects.at(i).mesh);
        materials_.push_back(objects.at(i).material);
        geometries_.push_back(objects.at(i).geometry);
        selectable_.push_back(objects.at(i).selectable);
        transforms_.push_back(objects.at(i).transform);
    }

    for (std::size_t i = 0; i < objectCount(); ++i) {
        if (selectable_[i]) {
            selectedObject_ = static_cast<std::uint32_t>(i);
            break;
        }
    }
    // The parallel arrays are indexed together; they must never diverge in length.
    assert(materials_.size() == objectCount() && geometries_.size() == objectCount() &&
           selectable_.size() == objectCount() && transforms_.size() == objectCount());
}

void Scene::setTransform(std::size_t i, const Transform& transform)
{
    transforms_.at(i) = transform;
}

void Scene::rotateSelected(const glm::vec2& deltaRadians)
{
    if (selectedObject_ >= objectCount() || !selectable_[selectedObject_]) return;
    transforms_[selectedObject_].rotation.x += deltaRadians.x;
    transforms_[selectedObject_].rotation.y += deltaRadians.y;
}

void Scene::selectNext()
{
    for (std::uint32_t step = 1; step <= objectCount(); ++step) {
        const auto next = (selectedObject_ + step) % objectCount();
        if (selectable_[next]) { selectedObject_ = next; break; }
    }
}

void Scene::selectPrevious()
{
    for (std::uint32_t step = 1; step <= objectCount(); ++step) {
        const auto next = (selectedObject_ + objectCount() - step) % objectCount();
        if (selectable_[next]) { selectedObject_ = next; break; }
    }
}

std::optional<uint32_t> Scene::pickObject(const glm::vec3& rayOrigin, const glm::vec3& rayDirection, const Assets& assets) const
{
    std::optional<uint32_t> closest;
    float closestDistance = std::numeric_limits<float>::infinity();
    if (glm::dot(rayDirection, rayDirection) == 0.0f) return std::nullopt;
    for (uint32_t i = 0; i < objectCount(); ++i) {
        const bool selectable = selectable_[i] != 0;
        const auto& transform = transforms_[i];
        if (!selectable || transform.scale.x == 0.0f ||
            transform.scale.y == 0.0f || transform.scale.z == 0.0f) continue;
        const glm::mat4 model = transform.matrix();
        const glm::mat4 inverseModel = glm::inverse(model);
        const glm::vec3 localOrigin(inverseModel * glm::vec4(rayOrigin, 1.0f));
        // Do not normalize: preserve the world ray parameter across different scales.
        const glm::vec3 localDirection(inverseModel * glm::vec4(rayDirection, 0.0f));
        const auto& bounds = assets.mesh(meshes_[i]).range.boundingBox;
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
    if (index < objectCount() && selectable_.at(index)) selectedObject_ = index;
}

std::uint32_t Scene::selectedObject() const
{
    return selectedObject_;
}


BoundingBox Scene::bounds(const Assets& assets) const {
    BoundingBox result{glm::vec3(std::numeric_limits<float>::infinity()),
                       glm::vec3(-std::numeric_limits<float>::infinity())};
    bool found = false;
    for (uint32_t i = 0; i < objectCount(); i++) {
        if (!selectable_[i]) continue;
        const auto& transform = transforms_[i];
        const auto& box = assets.mesh(meshes_[i]).range.boundingBox;
        const auto matrix = transform.matrix();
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
