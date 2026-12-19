#include "application/Application.hpp"
#include "renderer/Assets.hpp"
#include "importers/gltf/GltfLoader.hpp"
#include "importers/stl/StlLoader.hpp"
#include "renderer/Renderer.hpp"
#include "application/Scene.hpp"
#include "renderer/vulkan/VulkanContext.hpp"
#include "application/Window.hpp"
#include "application/Light.hpp"
#include "renderer/pipelines/ShadowMap.hpp"
#include "ui/EditorUi.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <filesystem>
#include <stdexcept>
#include <cctype>
#include <utility>

Application::Application(std::uint32_t deviceIndex, std::filesystem::path modelPath)
    : deviceIndex_(deviceIndex), modelPath_(std::move(modelPath))
{
}

Application::~Application()
{
    shutdown();
}

void Application::initialize()
{
    const std::filesystem::path assetDirectory(GEOINSPECT_ASSET_DIR);
    window_ = std::make_unique<Window>();
    context_ = std::make_unique<VulkanContext>(*window_, deviceIndex_);
    shadowMap_ = std::make_unique<ShadowMap>(*context_);
    assets_ = std::make_unique<Assets>(*context_);
    // Keep the descriptor array valid even for an entirely untextured scene.
    const std::array<std::uint8_t, 4> white{255, 255, 255, 255};
    assets_->addTexture(white, 1, 1);
    if (modelPath_.empty()) modelPath_ = assetDirectory / "roundedCube.glb";
    std::string extension = modelPath_.extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
        [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    std::vector<RenderObject> objects;
    if (extension == ".stl") {
        const auto geometry = geometryStore_.add(StlLoader::load(modelPath_));
        const auto& data = geometryStore_.mesh(geometry);
        const auto meshHandle = assets_->addMesh(data.vertices, data.indices);
        Assets::Material material;
        material.doubleSided = true;
        material.baseColorFactor = glm::vec4(0.7f, 0.75f, 0.8f, 1);
        const auto materialHandle = assets_->addMaterial(material);
        RenderObject object{meshHandle, materialHandle, {}};
        object.geometry = geometry;
        object.transform.rotationPivot = data.boundingBox.min * 0.5f + data.boundingBox.max * 0.5f;
        objects.push_back(object);
    } else if (extension == ".gltf" || extension == ".glb") {
        objects = GltfLoader{}.load(modelPath_, geometryStore_, *assets_);
    } else {
        throw std::runtime_error("Unsupported model format: " + extension + ". Use .stl, .gltf, or .glb.");
    }
    if (objects.empty()) throw std::runtime_error("Model contains no renderable objects");
    scene_ = std::make_unique<Scene>(std::move(objects));
    frameModel();
    // Size lighting to the model instead of changing source geometry to fit a fixed demo scene.
    const auto bounds = scene_->bounds(*assets_);
    const glm::vec3 center = bounds.min * 0.5f + bounds.max * 0.5f;
    const float radius = std::max(glm::length((bounds.max - bounds.min) * 0.5f), 0.0001f);
    auto& light = scene_->light();
    light.position = center + glm::vec3(0, -3, 3) * radius;
    light.direction = center - light.position;
    light.shadowNearPlane = radius * 0.01f;
    light.shadowFarPlane = radius * 10.0f;
    renderer_ = std::make_unique<Renderer>(*context_, *window_, *assets_, *shadowMap_);
    running_ = true;
}

int Application::run()
{
    initialize();
    while (running_) {
        processEvents();
        if (!running_) {
            break;
        }

        // A suboptimal acquisition still owns an image: finish before resizing.
        if (!renderer_->drawFrame(*scene_)) {
            SDL_Delay(10);
            continue;
        }
    }
    shutdown();
    return EXIT_SUCCESS;
}

void Application::processEvents()
{
    SDL_Event event;
    while (running_ && window_->pollEvent(event)) {
        renderer_->ui().processEvent(event);
        handleEvent(event);
    }
}

void Application::frameModel()
{
    const auto extent = window_->framebufferExtent();
    if (extent.width == 0 || extent.height == 0) return;
    scene_->camera().frame(scene_->bounds(*assets_), static_cast<float>(extent.width) / extent.height);
}

void Application::handleEvent(const SDL_Event& event)
{
    switch (event.type) {
    case SDL_EVENT_QUIT:
        running_ = false;
        break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        drag_ = Drag::None;
        break;
    case SDL_EVENT_MOUSE_WHEEL:
        if (!renderer_->ui().wantsMouse())
            scene_->camera().zoom(event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -event.wheel.y : event.wheel.y);
        break;
    case SDL_EVENT_MOUSE_MOTION:
        if (drag_ == Drag::Orbit && (event.motion.state & SDL_BUTTON_RMASK)) {
            scene_->camera().orbit({-event.motion.xrel * 0.005f, -event.motion.yrel * 0.005f});
        } else if (drag_ == Drag::Pan && (event.motion.state & SDL_BUTTON_MMASK)) {
            int width, height;
            SDL_GetWindowSize(window_->nativeHandle(), &width, &height);
            scene_->camera().pan({event.motion.xrel, event.motion.yrel}, static_cast<float>(height));
        } else if (drag_ == Drag::Object && (event.motion.state & SDL_BUTTON_LMASK)) {
            scene_->rotateSelected({-event.motion.yrel * 0.005f, event.motion.xrel * 0.005f});
        }
        break;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if ((drag_ == Drag::Orbit && event.button.button == SDL_BUTTON_RIGHT) ||
            (drag_ == Drag::Pan && event.button.button == SDL_BUTTON_MIDDLE) ||
            (drag_ == Drag::Object && event.button.button == SDL_BUTTON_LEFT)) drag_ = Drag::None;
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (renderer_->ui().wantsMouse()) break;
        if (event.button.button == SDL_BUTTON_RIGHT) { drag_ = Drag::Orbit; break; }
        if (event.button.button == SDL_BUTTON_MIDDLE) { drag_ = Drag::Pan; break; }
        if (event.button.button == SDL_BUTTON_LEFT && (SDL_GetModState() & SDL_KMOD_CTRL)) {
            drag_ = Drag::Object;
            break;
        }
        if (event.button.button != SDL_BUTTON_LEFT || renderer_->ui().wantsMouse()) {
            break;
        } else {
            int windowWidth, windowHeight;
            SDL_GetWindowSize(window_->nativeHandle(), &windowWidth, &windowHeight);

            const VkExtent2D extent = window_->framebufferExtent();
            if (windowWidth <= 0 || windowHeight <= 0 ||
                extent.width == 0 || extent.height == 0) {
                break;
            }

            const float aspectRatio =
                static_cast<float>(extent.width) / extent.height;

            const glm::mat4 inverseVP = glm::inverse(
                scene_->camera().projection(aspectRatio) * scene_->camera().view());

            const float x = 2.0f * event.button.x / windowWidth - 1.0f;
            const float y = 2.0f * event.button.y / windowHeight - 1.0f;

            glm::vec4 nearPoint = inverseVP * glm::vec4(x, y, 0.0f, 1.0f);
            glm::vec4 farPoint  = inverseVP * glm::vec4(x, y, 1.0f, 1.0f);

            nearPoint /= nearPoint.w;
            farPoint /= farPoint.w;

            const glm::vec3 rayOrigin = glm::vec3(nearPoint);
            const glm::vec3 rayDirection =
                glm::normalize(glm::vec3(farPoint - nearPoint));

            if (const auto hit =
                    scene_->pickObject(rayOrigin, rayDirection, *assets_)) {
                scene_->selectObject(*hit);
            }
            break;
        }
    case SDL_EVENT_KEY_DOWN:
        if (renderer_->ui().wantsKeyboard()) break;
        if (event.key.key == SDLK_F) frameModel();
        if (event.key.key == SDLK_RIGHT) {
            scene_->selectNext();
        } else if (event.key.key == SDLK_LEFT) {
            scene_->selectPrevious();
        }

        if (event.key.key == SDLK_ESCAPE) {
            running_ = false;
        }

        break;
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        renderer_->requestResize();
        break;
    default:
        break;
    }
}

void Application::shutdown()
{
    running_ = false;
    if (context_) {
        context_->waitIdle();
    }
    renderer_.reset();
    shadowMap_.reset();
    scene_.reset();
    assets_.reset();
    context_.reset();
    window_.reset();
}
