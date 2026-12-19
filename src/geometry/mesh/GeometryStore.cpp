#include "geometry/mesh/GeometryStore.hpp"

GeometryHandle GeometryStore::add(MeshData mesh)
{
    if (mesh.vertices.size() <= 0 || mesh.indices.size() <= 0)
        throw std::invalid_argument("Mesh contains empty vertices or indices");

    if (meshes.size() >= invalidGeometry)
        throw std::invalid_argument("Mesh limit exceded");

    if (mesh.indices.size() % 3 != 0)
        throw std::invalid_argument("Incomplete triangle indices");

    for (auto index : mesh.indices) {
        if (index >= mesh.vertices.size())
            throw std::invalid_argument("Mesh index exceeds vertex count");
    }

    BoundingBox bounds{
        .min = mesh.vertices.front().position,
        .max = mesh.vertices.front().position,
    };

    for (const auto& vertex : mesh.vertices) {
        const auto& p = vertex.position;

        if (!std::isfinite(p.x) ||
            !std::isfinite(p.y) ||
            !std::isfinite(p.z)) {
            throw std::invalid_argument(
                "Mesh contains a non-finite vertex position");
        }

        bounds.min = glm::min(bounds.min, p);
        bounds.max = glm::max(bounds.max, p);
    }
    mesh.boundingBox = bounds;

    meshes.push_back(std::move(mesh));
    GeometryHandle handle = meshes.size() - 1;

    return handle;
}

const MeshData& GeometryStore::mesh(GeometryHandle handle) const
{
    return meshes.at(handle);
}