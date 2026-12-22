#pragma once

#include <vulkan/vulkan.h>
#include <vma/vk_mem_alloc.h>
#include <glm/glm.hpp>
#include "geometry/mesh/MeshData.hpp"
#include "application/SceneObject.hpp"
#include "geometry/mesh/BoundingBox.hpp"

#include <memory>
#include <array>
#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>

class VulkanContext;

// Owns GPU meshes, materials, textures, and upload commands.
class Assets {
public:
    using Vertex = MeshVertex;

    struct DrawRange {
        std::uint32_t firstIndex{0};
        std::uint32_t indexCount{0};
        BoundingBox boundingBox{};
    };

    struct Mesh {
        VkBuffer buffer{VK_NULL_HANDLE};
        VmaAllocation allocation{VK_NULL_HANDLE};
        VkDeviceSize indexOffset{0}; // Vertex and index data share one buffer.
        DrawRange range{};
        VkIndexType indexType{VK_INDEX_TYPE_UINT32};
    };

    struct Texture {
        VkImage image{VK_NULL_HANDLE};
        VmaAllocation allocation{VK_NULL_HANDLE};
        VkImageView view{VK_NULL_HANDLE};
        VkSampler sampler{VK_NULL_HANDLE};
    };

    struct Material {
        bool doubleSided{false};
        TextureHandle baseColorTexture{invalidHandle};
        TextureHandle normalTexture{invalidHandle}; // Reserved for future shading.
        TextureHandle metallicRoughnessTexture{invalidHandle};
        glm::vec4 baseColorFactor{1.0f};
        float metallic{0.0f};
        float roughness{0.5f};
        // Current Phong shader properties; metallic/roughness are not used yet.
        glm::vec3 specularColor{1.0f};
        float specularStrength{0.75f};
        float shininess{16.0f};
    };

    explicit Assets(VulkanContext& context);
    ~Assets();
    Assets(const Assets&) = delete;
    Assets& operator=(const Assets&) = delete;

    // Append-only handle APIs. Load textures before descriptor creation.
    MeshHandle loadMesh(const std::filesystem::path& path);
    MeshHandle addMesh(std::span<const Vertex> vertices, std::span<const uint32_t> indices);
    MeshHandle createPlane();
    TextureHandle loadTexture(const std::filesystem::path& path);
    MaterialHandle addMaterial(const Material& material);
    TextureHandle addTexture(
        std::span<const std::uint8_t> rgbaPixels,
        std::uint32_t width,
        std::uint32_t height);

    // Mutable access counts as a change: the renderer re-uploads materials when the version moves.
    Material& material(MaterialHandle index);
    std::span<const Material> materials() const { return materials_; }
    std::uint64_t materialsVersion() const { return materialsVersion_; }
    const Mesh& mesh(MeshHandle index) const;
    const Material& material(MaterialHandle index) const;
    const Texture& texture(TextureHandle index) const;
    std::span<const Texture> textures() const;

private:
    VkCommandBuffer beginUpload();
    void submitUploadAndWait(VkCommandBuffer commandBuffer);
    void cleanup();

    VulkanContext& context_; // Non-owning; context outlives Assets.

    std::vector<Mesh> meshes_;
    std::vector<Material> materials_;
    std::vector<Texture> textures_;
    std::uint64_t materialsVersion_{0};

    VkCommandPool uploadCommandPool_{VK_NULL_HANDLE};
};
