#include "renderer/SceneData.hpp"
#include "application/Scene.hpp"
#include "renderer/Assets.hpp"
#include "renderer/vulkan/Common.hpp"

FrameData makeFrameData(const Scene& scene, float aspectRatio)
{
    FrameData data{};

    data.projection = scene.camera().projection(aspectRatio);
    data.view = scene.camera().view();

    // Lighting uses view space; the editable light stays in world space.
    data.lightPos = data.view * glm::vec4(scene.light().position, 1.0f);
    const glm::vec3 lightDirection = glm::normalize(
        glm::mat3(data.view) * scene.light().direction);
    data.lightDirectionOuterCos = glm::vec4(lightDirection,
        glm::cos(glm::radians(scene.light().outerConeDegrees)));
    // The shadow matrix transforms world-space positions, independently of the camera.
    const auto& light = scene.light();
    const glm::vec3 worldLightDirection = glm::normalize(light.direction);
    const glm::vec3 lightUp = glm::abs(glm::dot(worldLightDirection, glm::vec3(0, 1, 0))) > 0.99f
        ? glm::vec3{0.0f, 0.0f, 1.0f} : glm::vec3(0, 1, 0);
    const glm::mat4 lightView = glm::lookAt(
        light.position, light.position + worldLightDirection, lightUp);
    const glm::mat4 lightProjection = glm::perspective(
        glm::radians(light.outerConeDegrees * 2.0f), 1.0f,
        light.shadowNearPlane, light.shadowFarPlane);
    data.lightViewProjection = lightProjection * lightView;
    data.cameraPosition = glm::vec4(scene.camera().position(), 1.0f);
    data.lightCone = glm::vec4(glm::cos(glm::radians(scene.light().innerConeDegrees)),
        0.0f, 0.0f, 0.0f);

    data.lightColorIntensity = glm::vec4(scene.light().color, scene.light().intensity);
    data.shadowNearPlane = light.shadowNearPlane;
    data.shadowFarPlane = light.shadowFarPlane;
    data.selected = scene.selectedObject();
    data.debugMode = static_cast<std::uint32_t>(scene.debugMode());
    return data;
}

void writeGPUObjects(const Scene& scene, std::span<GPUObject> out)
{
    const auto objectCount = scene.objectCount();
    const auto materials = scene.materials();
    chk(out.size() >= objectCount);
    for (std::size_t i = 0; i < objectCount; i++) {
        const auto& transform = scene.transform(i);
        GPUObject gpuObject;

        gpuObject.model = transform.matrix();
        gpuObject.normalMatrix = glm::transpose(glm::inverse(gpuObject.model));
        gpuObject.materialIndex = materials[i];
        gpuObject.color = glm::vec4(1.0f);
        out[i] = gpuObject;
    }
}

void writeGPUMaterials(const Assets& assets, std::span<GPUMaterial> out)
{
    const auto materials = assets.materials();
    chk(out.size() >= materials.size());
    for (std::size_t i = 0; i < materials.size(); i++) {
        const auto& material = materials[i];
        GPUMaterial gpuMaterial;

        gpuMaterial.doubleSided = material.doubleSided;
        gpuMaterial.baseColor = material.baseColorFactor;
        gpuMaterial.specularShininess = glm::vec4(
            material.specularColor * material.specularStrength,
            material.shininess
        );
        gpuMaterial.textureIndex = material.baseColorTexture == invalidHandle
                    ? -1
                    : static_cast<int32_t>(material.baseColorTexture);

        out[i] = gpuMaterial;
    }
}
