#include "importers/gltf/GltfLoader.hpp"

#include <tiny_gltf.h>
#include <bit>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <functional>
#include <iostream>
#include <numeric>
#include <stdexcept>
#include <unordered_map>

namespace {
[[noreturn]] void fail(const std::string& message) {
    throw std::runtime_error("glTF: " + message);
}

template<class T>
const T& checked(const std::vector<T>& values, int index) {
    if (index < 0 || static_cast<std::size_t>(index) >= values.size())
        fail("invalid resource index");
    return values[index];
}

struct AccessorReader {
    const tinygltf::Accessor& accessor;
    const unsigned char* data;
    std::size_t stride;

    AccessorReader(const tinygltf::Model& model, int index, int type)
        : accessor(checked(model.accessors, index)) {
        if (accessor.type != type || accessor.sparse.isSparse || accessor.count == 0)
            fail("unsupported accessor type, sparse accessor, or empty accessor");
        const auto& view = checked(model.bufferViews, accessor.bufferView);
        const auto& buffer = checked(model.buffers, view.buffer);
        const int componentSize = tinygltf::GetComponentSizeInBytes(accessor.componentType);
        const int components = tinygltf::GetNumComponentsInType(type);
        const int byteStride = accessor.ByteStride(view);
        if (componentSize <= 0 || components <= 0 || byteStride <= 0)
            fail("invalid accessor layout");
        const auto elementSize = static_cast<std::size_t>(componentSize * components);
        stride = static_cast<std::size_t>(byteStride);
        if (stride < elementSize || view.byteOffset > buffer.data.size() ||
            view.byteLength > buffer.data.size() - view.byteOffset ||
            accessor.byteOffset > view.byteLength)
            fail("accessor exceeds its buffer");
        const auto available = view.byteLength - accessor.byteOffset;
        if (available < elementSize || (accessor.count - 1) > (available - elementSize) / stride)
            fail("accessor exceeds its buffer view");
        data = buffer.data.data() + view.byteOffset + accessor.byteOffset;
    }

    template<class T> T read(std::size_t index, std::size_t component = 0) const {
        static_assert(std::endian::native == std::endian::little);
        T value;
        std::memcpy(&value, data + index * stride + component * sizeof(T), sizeof(T));
        return value;
    }
};

struct PrimitiveData {
    std::vector<Assets::Vertex> vertices;
    std::vector<uint32_t> indices;
    int material;
};

PrimitiveData decodePrimitive(const tinygltf::Model& model, const tinygltf::Primitive& primitive) {
    if (primitive.mode != -1 && primitive.mode != TINYGLTF_MODE_TRIANGLES)
        fail("only triangle primitives are supported");
    if (!primitive.targets.empty()) fail("morph targets are not supported yet");
    const auto position = primitive.attributes.find("POSITION");
    if (position == primitive.attributes.end()) fail("primitive has no POSITION attribute");
    AccessorReader positions(model, position->second, TINYGLTF_TYPE_VEC3);
    if (positions.accessor.componentType != TINYGLTF_COMPONENT_TYPE_FLOAT || positions.accessor.normalized)
        fail("POSITION must contain floats");
    if (positions.accessor.count > UINT32_MAX) fail("too many vertices");
    PrimitiveData result{{}, {}, primitive.material};
    result.vertices.resize(positions.accessor.count);
    for (std::size_t i = 0; i < result.vertices.size(); ++i)
        for (int c = 0; c < 3; ++c) result.vertices[i].position[c] = positions.read<float>(i, c);

    if (primitive.indices >= 0) {
        AccessorReader indices(model, primitive.indices, TINYGLTF_TYPE_SCALAR);
        if (indices.accessor.normalized || indices.accessor.count > UINT32_MAX)
            fail("invalid index accessor");
        result.indices.resize(indices.accessor.count);
        for (std::size_t i = 0; i < result.indices.size(); ++i) {
            switch (indices.accessor.componentType) {
            case TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE: result.indices[i] = indices.read<uint8_t>(i); break;
            case TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT: result.indices[i] = indices.read<uint16_t>(i); break;
            case TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT: result.indices[i] = indices.read<uint32_t>(i); break;
            default: fail("unsupported index component type");
            }
        }
    } else {
        result.indices.resize(result.vertices.size());
        std::iota(result.indices.begin(), result.indices.end(), 0u);
    }
    if (result.indices.size() % 3 != 0) fail("incomplete triangle");
    for (auto index : result.indices)
        if (index >= result.vertices.size()) fail("index exceeds vertex count");

    const auto normal = primitive.attributes.find("NORMAL");
    if (normal != primitive.attributes.end()) {
        AccessorReader normals(model, normal->second, TINYGLTF_TYPE_VEC3);
        if (normals.accessor.componentType != TINYGLTF_COMPONENT_TYPE_FLOAT ||
            normals.accessor.normalized || normals.accessor.count != result.vertices.size())
            fail("invalid NORMAL accessor");
        for (std::size_t i = 0; i < result.vertices.size(); ++i)
            for (int c = 0; c < 3; ++c) result.vertices[i].normal[c] = normals.read<float>(i, c);
    }
    const auto uv = primitive.attributes.find("TEXCOORD_0");
    if (uv != primitive.attributes.end()) {
        AccessorReader uvs(model, uv->second, TINYGLTF_TYPE_VEC2);
        if (uvs.accessor.count != result.vertices.size()) fail("UV count differs from position count");
        for (std::size_t i = 0; i < result.vertices.size(); ++i) {
            for (int c = 0; c < 2; ++c) {
                float value;
                if (uvs.accessor.componentType == TINYGLTF_COMPONENT_TYPE_FLOAT && !uvs.accessor.normalized)
                    value = uvs.read<float>(i, c);
                else if (uvs.accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE && uvs.accessor.normalized)
                    value = uvs.read<uint8_t>(i, c) / 255.0f;
                else if (uvs.accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT && uvs.accessor.normalized)
                    value = uvs.read<uint16_t>(i, c) / 65535.0f;
                else fail("unsupported UV format");
                result.vertices[i].uv[c] = value;
            }
        }
    }
    for (const auto& vertex : result.vertices) {
        for (int c = 0; c < 3; ++c)
            if (!std::isfinite(vertex.position[c]) || !std::isfinite(vertex.normal[c])) fail("non-finite vertex data");
        if (!std::isfinite(vertex.uv.x) || !std::isfinite(vertex.uv.y)) fail("non-finite UV");
    }
    if (normal == primitive.attributes.end()) {
        std::vector<Assets::Vertex> expanded;
        expanded.reserve(result.indices.size());
        for (std::size_t i = 0; i < result.indices.size(); i += 3) {
            const auto& a = result.vertices[result.indices[i]];
            const auto& b = result.vertices[result.indices[i + 1]];
            const auto& c = result.vertices[result.indices[i + 2]];
            const auto cross = glm::cross(b.position - a.position, c.position - a.position);
            const float length = glm::length(cross);
            if (!std::isfinite(length) || length == 0) fail("cannot generate normal for degenerate triangle");
            for (int j = 0; j < 3; ++j) {
                auto vertex = result.vertices[result.indices[i + j]];
                vertex.normal = cross / length;
                expanded.push_back(vertex);
            }
        }
        result.vertices = std::move(expanded);
        std::iota(result.indices.begin(), result.indices.end(), 0u);
    }
    return result;
}

glm::mat4 nodeMatrix(const tinygltf::Node& node) {
    glm::mat4 matrix(1.0f);
    if (!node.matrix.empty()) {
        if (node.matrix.size() != 16) fail("invalid node matrix");
        for (int i = 0; i < 16; ++i) matrix[i / 4][i % 4] = static_cast<float>(node.matrix[i]);
    } else {
        glm::vec3 translation(0), scale(1);
        glm::quat rotation(1, 0, 0, 0);
        if (!node.translation.empty()) {
            if (node.translation.size() != 3) fail("invalid translation");
            for (int i = 0; i < 3; ++i) translation[i] = static_cast<float>(node.translation[i]);
        }
        if (!node.scale.empty()) {
            if (node.scale.size() != 3) fail("invalid scale");
            for (int i = 0; i < 3; ++i) scale[i] = static_cast<float>(node.scale[i]);
        }
        if (!node.rotation.empty()) {
            if (node.rotation.size() != 4) fail("invalid rotation");
            rotation = glm::quat(node.rotation[3], node.rotation[0], node.rotation[1], node.rotation[2]);
            if (glm::length(rotation) == 0) fail("zero rotation quaternion");
            rotation = glm::normalize(rotation);
        }
        matrix = glm::translate(matrix, translation) * glm::mat4_cast(rotation) * glm::scale(glm::mat4(1), scale);
    }
    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 4; ++r)
            if (!std::isfinite(matrix[c][r])) fail("non-finite node transform");
    return matrix;
}
}

std::vector<RenderObject> GltfLoader::load(const std::filesystem::path& path, GeometryStore& geometryStore, Assets& assets) {
    tinygltf::TinyGLTF loader;
    tinygltf::Model model;
    std::string error, warning;
    std::string extension = path.extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
        [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    const bool loaded = extension == ".glb"
        ? loader.LoadBinaryFromFile(&model, &error, &warning, path.string())
        : loader.LoadASCIIFromFile(&model, &error, &warning, path.string());
    if (!warning.empty()) std::cerr << "glTF warning: " << warning << '\n';
    if (!loaded) fail("could not load " + path.string() + ": " + error);
    if (!model.extensionsRequired.empty()) fail("required extensions are not supported yet");
    if (!model.animations.empty()) fail("animation is not supported yet");
    if (model.scenes.empty()) fail("file has no scene");
    const auto& scene = checked(model.scenes, model.defaultScene >= 0 ? model.defaultScene : 0);

    struct Instance { int mesh; glm::mat4 matrix; };
    std::vector<Instance> instances;
    std::vector<bool> visited(model.nodes.size(), false);
    std::function<void(int, const glm::mat4&)> visit = [&](int index, const glm::mat4& parent) {
        const auto& node = checked(model.nodes, index);
        if (visited[index]) fail("cycle or repeated node in scene");
        visited[index] = true;
        if (node.skin >= 0) fail("skinning is not supported yet");
        const auto world = parent * nodeMatrix(node);
        const float determinant = glm::determinant(world);
        if (!std::isfinite(determinant) || determinant <= 0)
            fail("singular or mirrored node transforms are not supported yet");
        if (node.mesh >= 0) { checked(model.meshes, node.mesh); instances.push_back({node.mesh, world}); }
        for (int child : node.children) visit(child, world);
    };
    // The existing renderer uses +Y down; rotate glTF's +Y-up space by 180 degrees about X.
    const auto basis = glm::scale(glm::mat4(1), glm::vec3(1, -1, -1));
    for (int root : scene.nodes) visit(root, basis);

    std::unordered_map<int, std::vector<PrimitiveData>> decoded;
    for (const auto& instance : instances) {
        if (decoded.contains(instance.mesh)) continue;
        auto& primitives = decoded[instance.mesh];
        for (const auto& primitive : model.meshes[instance.mesh].primitives)
            primitives.push_back(decodePrimitive(model, primitive));
    }
    std::unordered_map<int, Assets::Material> materials;
    for (const auto& [mesh, primitives] : decoded) {
        for (const auto& primitive : primitives) {
            if (materials.contains(primitive.material)) continue;
            Assets::Material material;
            if (primitive.material >= 0) {
                const auto& source = checked(model.materials, primitive.material);
                const auto& pbr = source.pbrMetallicRoughness;
                material.doubleSided = source.doubleSided;
                if (source.alphaMode != "OPAQUE")
                    fail("transparent materials are not supported yet");
                if (pbr.baseColorTexture.index >= 0 || pbr.metallicRoughnessTexture.index >= 0 ||
                    source.normalTexture.index >= 0 || source.occlusionTexture.index >= 0 || source.emissiveTexture.index >= 0)
                    fail("textured materials are not supported yet");
                if (pbr.baseColorFactor.size() != 4) fail("invalid base color");
                for (int i = 0; i < 4; ++i) material.baseColorFactor[i] = static_cast<float>(pbr.baseColorFactor[i]);
                material.metallic = static_cast<float>(pbr.metallicFactor);
                material.roughness = static_cast<float>(pbr.roughnessFactor);
            }
            materials.emplace(primitive.material, material);
        }
    }
    // Validate all CPU data before registering GPU assets.
    std::unordered_map<int, MaterialHandle> materialHandles;
    for (const auto& [index, material] : materials) materialHandles[index] = assets.addMaterial(material);
    std::unordered_map<int, std::vector<RenderObject>> meshes;
    for (auto& [index, primitives] : decoded) {
        for (auto& primitive : primitives) {
            MeshData data;
            data.vertices = std::move(primitive.vertices);
            data.indices = std::move(primitive.indices);

            const GeometryHandle geometry = geometryStore.add(std::move(data));
            const auto& stored = geometryStore.mesh(geometry);
            const MeshHandle gpuMesh = assets.addMesh(stored.vertices, stored.indices);

            RenderObject object{};
            object.geometry = geometry;
            object.mesh = gpuMesh;
            object.material = materialHandles.at(primitive.material);

            meshes[index].push_back(object);
        }
    }
    std::vector<RenderObject> objects;
    for (const auto& instance : instances) {
        for (auto object : meshes[instance.mesh]) {
            object.transform.importedMatrix = instance.matrix;
            const auto& bounds = geometryStore.mesh(object.geometry).boundingBox;
            const glm::vec3 center = (bounds.min + bounds.max) * 0.5f;
            object.transform.rotationPivot = glm::vec3(instance.matrix * glm::vec4(center, 1.0f));
            objects.push_back(object);
        }
    }
    return objects;
}
