#include "renderer/Assets.hpp"
#include "renderer/vulkan/Common.hpp"
#include "renderer/vulkan/VulkanContext.hpp"

#include <algorithm>
#include <cstring>
#include <memory>
#include <cmath>
#include <limits>
#include <stdexcept>

#include <ktx.h>
#include <ktxvulkan.h>
#define TINYOBJLOADER_IMPLEMENTATION
#include <tiny_obj_loader.h>

Assets::Assets(VulkanContext &context) : context_(context)
{
    VkCommandPoolCreateInfo info{
        .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT,
        .queueFamilyIndex = context_.graphicsQueueFamily(),
    };
    chk(vkCreateCommandPool(context_.device(), &info, nullptr, &uploadCommandPool_));
}

Assets::~Assets()
{
    context_.waitIdle();
    cleanup();
}

namespace {
// Reserve before creating GPU resources so the later push_back cannot throw and leak them.
// reserve(size() + 1) would allocate exactly one more slot and copy the vector on every add.
template<class T>
void reserveOneMore(std::vector<T>& values)
{
    if (values.size() == values.capacity()) {
        values.reserve(std::max<std::size_t>(8, values.capacity() * 2));
    }
}

MeshData loadMeshData(const std::filesystem::path& path)
{
    const auto filename = path.string();
    auto fail = [&filename](const std::string& reason) {
        throw std::runtime_error("Could not load mesh '" + filename + "': " + reason);
    };
    tinyobj::attrib_t attrib;
    std::vector<tinyobj::shape_t> shapes;
    std::vector<tinyobj::material_t> materials;
    std::string warning, error;
    auto materialDirectory = path.parent_path().string();
    if (!materialDirectory.empty()) {
        materialDirectory += std::filesystem::path::preferred_separator;
    }
    const bool loaded = tinyobj::LoadObj(&attrib, &shapes, &materials, &warning, &error,
                                       filename.c_str(), materialDirectory.c_str(), true);
    if (!warning.empty()) {
        std::cerr << "Mesh '" << filename << "': " << warning << '\n';
    }
    if (!loaded || !error.empty()) {
        fail(error.empty() ? "OBJ parser failed" : error);
    }
    if (attrib.vertices.size() % 3 != 0 || attrib.normals.size() % 3 != 0 || attrib.texcoords.size() % 2 != 0) {
        fail("incomplete vertex attribute data");
    }
    std::size_t totalIndices = 0;
    for (const auto& shape : shapes) {
        if (shape.mesh.indices.size() % 3 != 0 ||
            shape.mesh.num_face_vertices.size() != shape.mesh.indices.size() / 3 ||
            std::any_of(shape.mesh.num_face_vertices.begin(), shape.mesh.num_face_vertices.end(),
                        [](auto count) { return count != 3; })) {
            fail("shape '" + shape.name + "' is not a triangulated mesh");
        }
        if (shape.mesh.indices.size() > std::numeric_limits<std::uint32_t>::max() - totalIndices) {
            fail("too many indices for a 32-bit draw count");
        }
        totalIndices += shape.mesh.indices.size();
    }
    if (totalIndices == 0) {
        fail("no triangles found");
    }
    // One expanded vertex and one sequential index per OBJ face corner.
    constexpr auto bytesPerCorner = sizeof(Assets::Vertex) + sizeof(std::uint32_t);
    if (totalIndices > std::numeric_limits<std::size_t>::max() / bytesPerCorner ||
        totalIndices > std::numeric_limits<VkDeviceSize>::max() / bytesPerCorner) {
        fail("mesh buffer size overflows");
    }
    MeshData data;
    data.vertices.reserve(totalIndices);
    data.indices.reserve(totalIndices);
    auto validIndex = [](int index, std::size_t count) {
        return index >= 0 && static_cast<std::size_t>(index) < count;
    };
    for (const auto& shape : shapes) {
        for (const auto& index : shape.mesh.indices) {
            const auto location = "shape '" + shape.name + "', corner " + std::to_string(data.indices.size());
            if (!validIndex(index.vertex_index, attrib.vertices.size() / 3)) {
                fail(location + ": missing or invalid position index " + std::to_string(index.vertex_index));
            }
            // Normals and UVs are required by this textured, lit renderer.
            if (!validIndex(index.normal_index, attrib.normals.size() / 3)) {
                fail(location + ": missing or invalid normal index " + std::to_string(index.normal_index));
            }
            if (!validIndex(index.texcoord_index, attrib.texcoords.size() / 2)) {
                fail(location + ": missing or invalid UV index " + std::to_string(index.texcoord_index));
            }
            const auto position = static_cast<std::size_t>(index.vertex_index) * 3;
            const auto normal = static_cast<std::size_t>(index.normal_index) * 3;
            const auto uv = static_cast<std::size_t>(index.texcoord_index) * 2;
            Assets::Vertex vertex{
                .position = {attrib.vertices[position], -attrib.vertices[position + 1], attrib.vertices[position + 2]},
                .normal = {attrib.normals[normal], -attrib.normals[normal + 1], attrib.normals[normal + 2]},
                .uv = {attrib.texcoords[uv], 1.0f - attrib.texcoords[uv + 1]},
            };
            if (data.vertices.empty()) {
                data.boundingBox = {vertex.position, vertex.position};
            } else {
                data.boundingBox.min = glm::min(data.boundingBox.min, vertex.position);
                data.boundingBox.max = glm::max(data.boundingBox.max, vertex.position);
            }
            for (float value : {vertex.position.x, vertex.position.y, vertex.position.z,
                                vertex.normal.x, vertex.normal.y, vertex.normal.z, vertex.uv.x, vertex.uv.y}) {
                if (!std::isfinite(value)) {
                    fail(location + ": non-finite vertex attribute");
                }
            }
            data.indices.push_back(static_cast<std::uint32_t>(data.vertices.size()));
            data.vertices.push_back(vertex);
        }
    }
    return data;
}
} // namespace

MeshHandle Assets::loadMesh(const std::filesystem::path& path)
{
    // Finish all parsing and validation before allocating GPU resources.
    auto data = loadMeshData(path);
    return addMesh(data.vertices, data.indices);
}

MeshHandle Assets::addMesh(std::span<const Vertex> vertices, std::span<const uint32_t> indices)
{
    Mesh mesh;

    if (vertices.empty()) {
        throw std::runtime_error("Cannot create a mesh without vertices");
    }

    if (indices.empty() || indices.size() % 3 != 0 || indices.size() > UINT32_MAX)
        throw std::runtime_error("Invalid triangle index count");
    for (auto index : indices)
        if (index >= vertices.size()) throw std::runtime_error("Mesh index exceeds vertex count");
    for (const auto& vertex : vertices)
        for (int c = 0; c < 3; ++c)
            if (!std::isfinite(vertex.position[c])) throw std::runtime_error("Non-finite vertex position");

    if (meshes_.size() >= invalidHandle) throw std::overflow_error("Asset handle capacity exhausted");
    reserveOneMore(meshes_);

    glm::vec3 minPosition = vertices.front().position;
    glm::vec3 maxPosition = vertices.front().position;

    const auto meshIndexCount = static_cast<uint32_t>(indices.size());

    for (const auto& vertex : vertices) {
        minPosition = glm::min(minPosition, vertex.position);
        maxPosition = glm::max(maxPosition, vertex.position);
    }

    const VkDeviceSize vertexBytes = sizeof(Vertex) * vertices.size();
    const VkDeviceSize indexBytes = sizeof(uint32_t) * indices.size();

    // Stage through host memory: a host-visible mesh buffer may live in system RAM on
    // discrete GPUs, making every draw fetch vertices across PCIe.
    VkBuffer stagingBuffer{VK_NULL_HANDLE};
    VmaAllocation stagingAllocation{VK_NULL_HANDLE};
    VkBufferCreateInfo stagingCI{
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = vertexBytes + indexBytes,
        .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
    };
    VmaAllocationCreateInfo stagingAI{
        .flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT,
        .usage = VMA_MEMORY_USAGE_AUTO,
    };
    VmaAllocationInfo mappedInfo{};
    chk(vmaCreateBuffer(context_.allocator(), &stagingCI, &stagingAI, &stagingBuffer, &stagingAllocation, &mappedInfo));
    std::memcpy(mappedInfo.pMappedData, vertices.data(), static_cast<size_t>(vertexBytes));
    std::memcpy(static_cast<char*>(mappedInfo.pMappedData) + vertexBytes, indices.data(), static_cast<size_t>(indexBytes));
    chk(vmaFlushAllocation(context_.allocator(), stagingAllocation, 0, VK_WHOLE_SIZE));

    VkBufferCreateInfo bufferCI{
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = vertexBytes + indexBytes,
        .usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
    };
    VmaAllocationCreateInfo bufferAI{.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE};
    chk(vmaCreateBuffer(context_.allocator(), &bufferCI, &bufferAI, &mesh.buffer, &mesh.allocation, nullptr));

    VkCommandBuffer cbOneTime = beginUpload();
    VkBufferCopy copyRegion{.size = vertexBytes + indexBytes};
    vkCmdCopyBuffer(cbOneTime, stagingBuffer, mesh.buffer, 1, &copyRegion);
    VkBufferMemoryBarrier2 barrierMeshRead{
        .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2,
        .srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT,
        .srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
        .dstStageMask = VK_PIPELINE_STAGE_2_VERTEX_ATTRIBUTE_INPUT_BIT | VK_PIPELINE_STAGE_2_INDEX_INPUT_BIT,
        .dstAccessMask = VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_2_INDEX_READ_BIT,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .buffer = mesh.buffer,
        .size = VK_WHOLE_SIZE,
    };
    VkDependencyInfo barrierMeshInfo{.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
                                     .bufferMemoryBarrierCount = 1,
                                     .pBufferMemoryBarriers = &barrierMeshRead};
    vkCmdPipelineBarrier2(cbOneTime, &barrierMeshInfo);
    submitUploadAndWait(cbOneTime);
    vmaDestroyBuffer(context_.allocator(), stagingBuffer, stagingAllocation);
    mesh.indexOffset = vertexBytes;

    BoundingBox boundingBox{.min = minPosition, .max = maxPosition};
    mesh.range = {0, meshIndexCount, boundingBox};
    mesh.indexType = VK_INDEX_TYPE_UINT32;
    meshes_.push_back(mesh);
    return static_cast<MeshHandle>(meshes_.size() - 1);
}

MeshHandle Assets::createPlane()
{
    // This scene uses +Y downward. The floor faces upward, toward -Y.
    const std::array<Vertex, 4> vertices{{
        {{-1.0f, 0.0f, -1.0f}, {0, -1, 0}, {0, 0}},
        {{ 1.0f, 0.0f, -1.0f}, {0, -1, 0}, {1, 0}},
        {{ 1.0f, 0.0f,  1.0f}, {0, -1, 0}, {1, 1}},
        {{-1.0f, 0.0f,  1.0f}, {0, -1, 0}, {0, 1}},
    }};
    constexpr std::array<std::uint32_t, 6> indices{0, 1, 2, 0, 2, 3};
    return addMesh(vertices, indices);
}

TextureHandle Assets::loadTexture(const std::filesystem::path& path)
{
    if (textures_.size() >= invalidHandle) throw std::overflow_error("Asset handle capacity exhausted");
    reserveOneMore(textures_);
    Texture texture{};
    ktxTexture *source{nullptr};
    const auto filename = path.string();
    const auto result =
        ktxTexture_CreateFromNamedFile(filename.c_str(), KTX_TEXTURE_CREATE_LOAD_IMAGE_DATA_BIT, &source);
    if (result != KTX_SUCCESS || source == nullptr)
    {
        std::cerr << "Could not load texture " << filename << " (KTX error " << result << ")\n";
        std::exit(EXIT_FAILURE);
    }
    std::unique_ptr<ktxTexture, decltype(&ktxTexture_Destroy)> sourceOwner(source, &ktxTexture_Destroy);
    // This loader handles one ordinary 2D color texture, with mip data in the file.
    chk(source->numDimensions == 2 && !source->isArray && !source->isCubemap && source->numFaces == 1 &&
        source->numLevels > 0 && source->numLevels <= 32 && source->baseWidth > 0 && source->baseHeight > 0 &&
        source->pData != nullptr && source->dataSize > 0);
    const VkFormat format = ktxTexture_GetVkFormat(source);
    chk(format != VK_FORMAT_UNDEFINED);
    VkFormatProperties properties{};
    vkGetPhysicalDeviceFormatProperties(context_.physicalDevice(), format, &properties);
    constexpr VkFormatFeatureFlags required = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
                                              VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT |
                                              VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
    chk((properties.optimalTilingFeatures & required) == required);
    VkImageCreateInfo texImgCI{.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
                               .imageType = VK_IMAGE_TYPE_2D,
                               .format = format,
                               .extent = {.width = source->baseWidth, .height = source->baseHeight, .depth = 1},
                               .mipLevels = source->numLevels,
                               .arrayLayers = 1,
                               .samples = VK_SAMPLE_COUNT_1_BIT,
                               .tiling = VK_IMAGE_TILING_OPTIMAL,
                               .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                               .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED};
    VmaAllocationCreateInfo texImageAllocCI{.usage = VMA_MEMORY_USAGE_AUTO};
    chk(vmaCreateImage(context_.allocator(), &texImgCI, &texImageAllocCI, &texture.image, &texture.allocation,
                       nullptr));
    VkImageViewCreateInfo texImgViewCI{.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
                                       .image = texture.image,
                                       .viewType = VK_IMAGE_VIEW_TYPE_2D,
                                       .format = texImgCI.format,
                                       .subresourceRange = {.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                                                            .levelCount = source->numLevels,
                                                            .layerCount = 1}};
    chk(vkCreateImageView(context_.device(), &texImgViewCI, nullptr, &texture.view));

    VkBuffer imgSrcBuffer{};
    VmaAllocation imgSrcAllocation{};
    VkBufferCreateInfo imgSrcBufferCI{.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
                                      .size = static_cast<VkDeviceSize>(source->dataSize),
                                      .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT};
    VmaAllocationCreateInfo imgSrcAllocCI{.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
                                                   VMA_ALLOCATION_CREATE_MAPPED_BIT,
                                          .usage = VMA_MEMORY_USAGE_AUTO};
    VmaAllocationInfo imgSrcAllocInfo{};
    chk(vmaCreateBuffer(context_.allocator(), &imgSrcBufferCI, &imgSrcAllocCI, &imgSrcBuffer, &imgSrcAllocation,
                        &imgSrcAllocInfo));
    memcpy(imgSrcAllocInfo.pMappedData, source->pData, source->dataSize);
    chk(vmaFlushAllocation(context_.allocator(), imgSrcAllocation, 0, VK_WHOLE_SIZE));
    VkCommandBuffer cbOneTime = beginUpload();
    VkImageMemoryBarrier2 barrierTexImage{.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
                                          .srcStageMask = VK_PIPELINE_STAGE_2_NONE,
                                          .srcAccessMask = VK_ACCESS_2_NONE,
                                          .dstStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT,
                                          .dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
                                          .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                                          .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                          .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                                          .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                                          .image = texture.image,
                                          .subresourceRange = {.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                                                               .levelCount = source->numLevels,
                                                               .layerCount = 1}};
    VkDependencyInfo barrierTexInfo{.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
                                    .imageMemoryBarrierCount = 1,
                                    .pImageMemoryBarriers = &barrierTexImage};
    vkCmdPipelineBarrier2(cbOneTime, &barrierTexInfo);
    std::vector<VkBufferImageCopy> copyRegions{};
    for (uint32_t j = 0; j < source->numLevels; j++)
    {
        ktx_size_t mipOffset{0};
        KTX_error_code ret = ktxTexture_GetImageOffset(source, j, 0, 0, &mipOffset);
        chk(ret == KTX_SUCCESS);
        uint32_t rowLength{0};
        if (!source->isCompressed)
        {
            const auto elementSize = ktxTexture_GetElementSize(source);
            const auto rowPitch = ktxTexture_GetRowPitch(source, j);
            // Vulkan expresses row stride in texels. Reject unrepresentable KTX padding.
            if (elementSize == 0 || rowPitch % elementSize != 0)
            {
                std::cerr << "Unsupported padded row layout in " << filename << "\n";
                std::exit(EXIT_FAILURE);
            }
            rowLength = rowPitch / elementSize;
        }
        copyRegions.push_back({
            .bufferOffset = mipOffset,
            .bufferRowLength = rowLength,
            .imageSubresource{.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT, .mipLevel = (uint32_t)j, .layerCount = 1},
            .imageExtent{.width = std::max(1u, source->baseWidth >> j),
                         .height = std::max(1u, source->baseHeight >> j),
                         .depth = 1},
        });
    }
    vkCmdCopyBufferToImage(cbOneTime, imgSrcBuffer, texture.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                           static_cast<uint32_t>(copyRegions.size()), copyRegions.data());
    VkImageMemoryBarrier2 barrierTexRead{.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
                                         .srcStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT,
                                         .srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
                                         .dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                                         .dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
                                         .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                         .newLayout = VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL,
                                         .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                                         .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                                         .image = texture.image,
                                         .subresourceRange = {.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                                                              .levelCount = source->numLevels,
                                                              .layerCount = 1}};
    barrierTexInfo.pImageMemoryBarriers = &barrierTexRead;
    vkCmdPipelineBarrier2(cbOneTime, &barrierTexInfo);
    submitUploadAndWait(cbOneTime);
    vmaDestroyBuffer(context_.allocator(), imgSrcBuffer, imgSrcAllocation);

    VkSamplerCreateInfo samplerCI{
        .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = VK_FILTER_LINEAR,
        .minFilter = VK_FILTER_LINEAR,
        .mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR,
        .anisotropyEnable = VK_TRUE,
        .maxAnisotropy = std::min(8.0f, context_.deviceProperties().properties.limits.maxSamplerAnisotropy),
        .maxLod = static_cast<float>(source->numLevels - 1),
    };
    chk(vkCreateSampler(context_.device(), &samplerCI, nullptr, &texture.sampler));
    textures_.push_back(texture);
    TextureHandle texture_index = (textures_.size() - 1);
    return texture_index;
}

TextureHandle Assets::addTexture(std::span<const std::uint8_t> rgbaPixels, std::uint32_t width, std::uint32_t height)
{
    const auto maxDimension =
        context_.deviceProperties().properties.limits.maxImageDimension2D;

    if (width == 0 || height == 0 ||
        width > maxDimension || height > maxDimension) {
        throw std::runtime_error("Invalid texture dimensions");
    }

    const auto maxSize = std::numeric_limits<std::size_t>::max();
    if (std::size_t(width) > maxSize / 4 / height) {
        throw std::overflow_error("Texture byte count overflow");
    }

    const std::size_t byteCount = std::size_t(width) * height * 4;
    if (rgbaPixels.size() != byteCount) {
        throw std::runtime_error("Texture pixel count does not match dimensions");
    }

    if (textures_.size() >= invalidHandle)
        throw std::overflow_error("Asset handle capacity exhausted");

    reserveOneMore(textures_);

    Texture texture{};

    VkFormatProperties properties{};
    vkGetPhysicalDeviceFormatProperties(context_.physicalDevice(), VK_FORMAT_R8G8B8A8_SRGB, &properties);
    constexpr VkFormatFeatureFlags required = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
                                              VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT |
                                              VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
    chk((properties.optimalTilingFeatures & required) == required);
    VkImageCreateInfo texImgCI{.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
                               .imageType = VK_IMAGE_TYPE_2D,
                               .format = VK_FORMAT_R8G8B8A8_SRGB,
                               .extent = {.width = width, .height = height, .depth = 1},
                               .mipLevels = 1,
                               .arrayLayers = 1,
                               .samples = VK_SAMPLE_COUNT_1_BIT,
                               .tiling = VK_IMAGE_TILING_OPTIMAL,
                               .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                                        VK_IMAGE_USAGE_SAMPLED_BIT,
                               .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED};
    VmaAllocationCreateInfo texImageAllocCI{.usage = VMA_MEMORY_USAGE_AUTO};
    chk(vmaCreateImage(context_.allocator(), &texImgCI, &texImageAllocCI, &texture.image, &texture.allocation,
                       nullptr));
    VkImageViewCreateInfo texImgViewCI{.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
                                       .image = texture.image,
                                       .viewType = VK_IMAGE_VIEW_TYPE_2D,
                                       .format = texImgCI.format,
                                       .subresourceRange = {.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                                                            .levelCount = 1,
                                                            .layerCount = 1}};
    chk(vkCreateImageView(context_.device(), &texImgViewCI, nullptr, &texture.view));

    VkBuffer imgSrcBuffer{};
    VmaAllocation imgSrcAllocation{};
    VkBufferCreateInfo imgSrcBufferCI{.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
                                      .size = static_cast<VkDeviceSize>(rgbaPixels.size()),
                                      .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT};
    VmaAllocationCreateInfo imgSrcAllocCI{.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
                                                   VMA_ALLOCATION_CREATE_MAPPED_BIT,
                                          .usage = VMA_MEMORY_USAGE_AUTO};
    VmaAllocationInfo imgSrcAllocInfo{};
    chk(vmaCreateBuffer(context_.allocator(), &imgSrcBufferCI, &imgSrcAllocCI, &imgSrcBuffer, &imgSrcAllocation,
                        &imgSrcAllocInfo));
    memcpy(imgSrcAllocInfo.pMappedData, rgbaPixels.data(), rgbaPixels.size());
    chk(vmaFlushAllocation(context_.allocator(), imgSrcAllocation, 0, VK_WHOLE_SIZE));
    VkCommandBuffer cbOneTime = beginUpload();
    VkImageMemoryBarrier2 barrierTexImage{.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
                                          .srcStageMask = VK_PIPELINE_STAGE_2_NONE,
                                          .srcAccessMask = VK_ACCESS_2_NONE,
                                          .dstStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT,
                                          .dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
                                          .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                                          .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                          .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                                          .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                                          .image = texture.image,
                                          .subresourceRange = {.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                                                               .levelCount = 1,
                                                               .layerCount = 1}};
    VkDependencyInfo barrierTexInfo{.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
                                    .imageMemoryBarrierCount = 1,
                                    .pImageMemoryBarriers = &barrierTexImage};
    vkCmdPipelineBarrier2(cbOneTime, &barrierTexInfo);

    VkBufferImageCopy copyRegion{
        .bufferOffset = 0,
        .bufferRowLength = 0,
        .bufferImageHeight = 0,
        .imageSubresource{.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT, .mipLevel = 0, .layerCount = 1},
        .imageExtent{.width = width, .height = height, .depth = 1},
    };
    vkCmdCopyBufferToImage(cbOneTime, imgSrcBuffer, texture.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copyRegion);

    VkImageMemoryBarrier2 barrierTexRead{.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
                                         .srcStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT,
                                         .srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
                                         .dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                                         .dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
                                         .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                         .newLayout = VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL,
                                         .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                                         .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                                         .image = texture.image,
                                         .subresourceRange = {.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                                                              .levelCount = 1,
                                                              .layerCount = 1}};
    barrierTexInfo.pImageMemoryBarriers = &barrierTexRead;
    vkCmdPipelineBarrier2(cbOneTime, &barrierTexInfo);

    submitUploadAndWait(cbOneTime);
    vmaDestroyBuffer(context_.allocator(), imgSrcBuffer, imgSrcAllocation);

    VkSamplerCreateInfo samplerCI{
        .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = VK_FILTER_LINEAR,
        .minFilter = VK_FILTER_LINEAR,
        .mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR,
        .anisotropyEnable = VK_TRUE,
        .maxAnisotropy = std::min(8.0f, context_.deviceProperties().properties.limits.maxSamplerAnisotropy),
        .maxLod = 0,
    };
    chk(vkCreateSampler(context_.device(), &samplerCI, nullptr, &texture.sampler));
    textures_.push_back(texture);
    TextureHandle texture_index = (textures_.size() - 1);
    return texture_index;
}

MaterialHandle Assets::addMaterial(const Material& material)
{
    if (materials_.size() >= invalidHandle) throw std::overflow_error("Asset handle capacity exhausted");
    for (TextureHandle handle : {material.baseColorTexture, material.normalTexture, material.metallicRoughnessTexture}) {
        if (handle != invalidHandle && handle >= textures_.size()) {
            throw std::out_of_range("Material references an invalid texture handle");
        }
    }
    materials_.push_back(material);
    ++materialsVersion_;
    return static_cast<MaterialHandle>(materials_.size() - 1);
}

VkCommandBuffer Assets::beginUpload()
{
    VkCommandBuffer cbOneTime{};
    VkCommandBufferAllocateInfo cbOneTimeAI{.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
                                            .commandPool = uploadCommandPool_,
                                            .commandBufferCount = 1};
    chk(vkAllocateCommandBuffers(context_.device(), &cbOneTimeAI, &cbOneTime));
    VkCommandBufferBeginInfo cbOneTimeBI{.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
                                         .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    chk(vkBeginCommandBuffer(cbOneTime, &cbOneTimeBI));
    return cbOneTime;
}

void Assets::submitUploadAndWait(VkCommandBuffer commandBuffer)
{
    chk(vkEndCommandBuffer(commandBuffer));
    VkFenceCreateInfo fenceInfo{.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    VkFence fence{VK_NULL_HANDLE};
    chk(vkCreateFence(context_.device(), &fenceInfo, nullptr, &fence));
    VkCommandBufferSubmitInfo commandInfo{
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO,
        .commandBuffer = commandBuffer,
    };
    VkSubmitInfo2 submitInfo{
        .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2,
        .commandBufferInfoCount = 1,
        .pCommandBufferInfos = &commandInfo,
    };
    chk(vkQueueSubmit2(context_.graphicsQueue(), 1, &submitInfo, fence));
    chk(vkWaitForFences(context_.device(), 1, &fence, VK_TRUE, UINT64_MAX));
    vkDestroyFence(context_.device(), fence, nullptr);
    vkFreeCommandBuffers(context_.device(), uploadCommandPool_, 1, &commandBuffer);
}

void Assets::cleanup()
{
    for (const auto &texture : textures_)
    {
        vkDestroySampler(context_.device(), texture.sampler, nullptr);
        vkDestroyImageView(context_.device(), texture.view, nullptr);
        vmaDestroyImage(context_.allocator(), texture.image, texture.allocation);
    }
    for (const auto& mesh : meshes_) {
        vmaDestroyBuffer(context_.allocator(), mesh.buffer, mesh.allocation);
    }
    vkDestroyCommandPool(context_.device(), uploadCommandPool_, nullptr);
}

const Assets::Mesh& Assets::mesh(MeshHandle index) const
{
    return meshes_.at(index);
}

const Assets::Material& Assets::material(MaterialHandle index) const
{
    return materials_.at(index);
}

const Assets::Texture& Assets::texture(TextureHandle index) const
{
    return textures_.at(index);
}

std::span<const Assets::Texture> Assets::textures() const
{
    return textures_;
}

Assets::Material& Assets::material(MaterialHandle index)
{
    auto& result = materials_.at(index);
    ++materialsVersion_;
    return result;
}
