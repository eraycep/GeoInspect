#include "geometry/mesh/GeometryStore.hpp"
#include "importers/stl/StlLoader.hpp"

#include <iostream>
#include <limits>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

template<class Exception, class Action>
void expectException(Action action) {
    try { action(); }
    catch (const Exception&) { return; }
    throw std::runtime_error("Expected exception was not thrown");
}

MeshData triangle() {
    MeshData data;
    data.vertices = {
        {{-2, 3, 1}, {0, 0, 1}, {0, 0}},
        {{ 4,-5, 2}, {0, 1, 0}, {1, 0}},
        {{ 1, 2,-7}, {1, 0, 0}, {0, 1}},
    };
    data.indices = {2, 0, 1};
    // Deliberately stale importer bounds: the store must recompute them.
    data.boundingBox = {glm::vec3(999), glm::vec3(-999)};
    return data;
}

void testStorage() {
    static_assert(std::is_same_v<decltype(std::declval<const GeometryStore&>().mesh(0)), const MeshData&>);
    GeometryStore store;
    const auto source = triangle();
    const auto first = store.add(source);
    require(first != invalidGeometry, "Valid geometry needs a valid handle");
    const auto& stored = store.mesh(first);
    require(stored.boundingBox.min == glm::vec3(-2,-5,-7), "Incorrect minimum bounds");
    require(stored.boundingBox.max == glm::vec3(4,3,2), "Incorrect maximum bounds");
    require(stored.indices == source.indices, "Triangle order must be preserved");
    require(stored.vertices.size() == source.vertices.size(), "Vertex count changed");
    for (std::size_t i = 0; i < source.vertices.size(); ++i) {
        require(stored.vertices[i].position == source.vertices[i].position, "Position changed");
        require(stored.vertices[i].normal == source.vertices[i].normal, "Normal changed");
        require(stored.vertices[i].uv == source.vertices[i].uv, "UV changed");
    }

    auto other = triangle();
    for (auto& vertex : other.vertices) vertex.position += glm::vec3(10,20,30);
    const auto second = store.add(std::move(other));
    require(first != second, "Separate meshes need distinct handles");
    require(store.mesh(second).boundingBox.min == glm::vec3(8,15,23), "Second mesh bounds incorrect");
    // Resolve handles again after growth; element references are not promised to remain valid.
    for (int i = 0; i < 256; ++i) store.add(triangle());
    require(store.mesh(first).indices == source.indices, "Old handle changed after growth");
    require(store.mesh(first).boundingBox.min == glm::vec3(-2,-5,-7), "First mesh changed after growth");
    require(store.mesh(second).boundingBox.min == glm::vec3(8,15,23), "Second handle changed after growth");
    expectException<std::out_of_range>([&] { store.mesh(invalidGeometry); });
    expectException<std::out_of_range>([&] { store.mesh(10000); });
}

void testRejections() {
    GeometryStore store;
    expectException<std::out_of_range>([&] { store.mesh(0); });
    const auto first = store.add(triangle());
    auto reject = [&](MeshData data) {
        expectException<std::invalid_argument>([&] { store.add(std::move(data)); });
        require(store.mesh(first).indices == triangle().indices, "Failed insertion changed existing mesh");
        expectException<std::out_of_range>([&] { store.mesh(first + 1); });
    };
    auto bad = triangle(); bad.vertices.clear(); reject(std::move(bad));
    bad = triangle(); bad.indices.clear(); reject(std::move(bad));
    bad = triangle(); bad.indices.pop_back(); reject(std::move(bad));
    bad = triangle(); bad.indices.push_back(0); reject(std::move(bad));
    bad = triangle(); bad.indices[1] = 3; reject(std::move(bad));
    bad = triangle(); bad.indices[1] = std::numeric_limits<std::uint32_t>::max(); reject(std::move(bad));
    // Exercise every coordinate, including invalid data in the first and later vertices.
    for (std::size_t vertex = 0; vertex < 3; ++vertex) {
        for (int axis = 0; axis < 3; ++axis) {
            for (float value : {std::numeric_limits<float>::quiet_NaN(),
                                std::numeric_limits<float>::infinity(),
                                -std::numeric_limits<float>::infinity()}) {
                bad = triangle(); bad.vertices[vertex].position[axis] = value;
                reject(std::move(bad));
            }
        }
    }
    const auto next = store.add(triangle());
    require(next == first + 1, "Rejected insertions consumed handles");
}
}

int main(int argc, char** argv) {
    try {
        testStorage();
        testRejections();
        if (argc > 1) {
            GeometryStore store;
            const auto handle = store.add(StlLoader::load(argv[1]));
            require(store.mesh(handle).indices.size() == 12, "STL triangles lost during registration");
            require(store.mesh(handle).boundingBox.max == glm::vec3(20), "STL scale changed during registration");
        }
        std::cout << "GeometryStore checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
