#pragma once

#include <cstdint>
#include <memory>
#include <filesystem>

#include "geometry/mesh/GeometryStore.hpp"

union SDL_Event;
class Window;
class VulkanContext;
class Assets;
class Scene;
class Renderer;
class ShadowMap;

// Owns the components and coordinates initialization, input, rendering, and shutdown.
class Application {
public:
    static constexpr int windowWidth = 1280;
    static constexpr int windowHeight = 720;

    explicit Application(std::uint32_t deviceIndex = 0, std::filesystem::path modelPath = {});
    ~Application();
    Application(const Application&) = delete;
    Application& operator=(const Application&) = delete;

    int run();

private:
    void initialize();
    void processEvents();
    void frameModel();
    void handleEvent(const SDL_Event& event);
    void shutdown();

    std::uint32_t deviceIndex_{0};
    bool running_{false};
    std::filesystem::path modelPath_;
    enum class Drag { None, Orbit, Pan, Object };
    Drag drag_{Drag::None};

    // Reverse destruction order keeps dependencies alive through cleanup.
    // shutdown() must wait for the device before releasing GPU resources.
    std::unique_ptr<Window> window_;
    std::unique_ptr<VulkanContext> context_;
    std::unique_ptr<Assets> assets_;
    std::unique_ptr<Scene> scene_;
    std::unique_ptr<Renderer> renderer_;
    std::unique_ptr<ShadowMap> shadowMap_;
    GeometryStore geometryStore_;
};
