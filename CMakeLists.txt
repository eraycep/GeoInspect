# Copyright (c) 2025-2026, Sascha Willems
# SPDX-License-Identifier: MIT

cmake_minimum_required(VERSION 3.20 FATAL_ERROR)
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()
set(CMAKE_MODULE_PATH ${CMAKE_MODULE_PATH} "${CMAKE_SOURCE_DIR}/cmake")
include(FetchContent)
set(NAME GeoInspect)
project(${NAME})
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if (NOT IS_DIRECTORY $ENV{VULKAN_SDK})
    message(WARNING "Vulkan SDK not detected, if installed please set VULKAN_SDK env var or manually provide libraries")
else()
    message(STATUS "Found Vulkan SDK in $ENV{VULKAN_SDK}")
endif()

# Volk, VMA and Slang are taken from the SDK.
# SDL3 and glm are also provided by some SDK distributions.
include_directories(SYSTEM $ENV{VULKAN_SDK}/include)
# These are not part of the SDK
include_directories(external/tinyobj)
include_directories(external/ktx/include)
include_directories(external/ktx/other_include)

find_package (Vulkan REQUIRED)

# Compile TinyGLTF once; application files only include tiny_gltf.h.
set(TINYGLTF_BUILD_LOADER_EXAMPLE OFF CACHE BOOL "" FORCE)
set(TINYGLTF_BUILD_GL_EXAMPLES OFF CACHE BOOL "" FORCE)
set(TINYGLTF_BUILD_VALIDATOR_EXAMPLE OFF CACHE BOOL "" FORCE)
set(TINYGLTF_BUILD_BUILDER_EXAMPLE OFF CACHE BOOL "" FORCE)
set(TINYGLTF_HEADER_ONLY OFF CACHE BOOL "" FORCE)
set(TINYGLTF_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(tinygltf
    URL https://codeload.github.com/syoyo/tinygltf/tar.gz/refs/tags/v2.9.6
    URL_HASH SHA256=93e4dc0d2db81dcb8624379796244088e77c26252c73f2e50e4ff6e665af2f11)
FetchContent_MakeAvailable(tinygltf)

if (NOT WIN32)
    FetchContent_Declare(GLM
        GIT_REPOSITORY https://github.com/g-truc/glm
        GIT_TAG 1.0
        GIT_SHALLOW ON
        EXCLUDE_FROM_ALL
        SYSTEM)
    FetchContent_MakeAvailable(GLM)
endif()

set(KTX_DIR ${CMAKE_CURRENT_SOURCE_DIR}/external/ktx)
set(KTX_SOURCES
    ${KTX_DIR}/lib/texture.c
    ${KTX_DIR}/lib/hashlist.c
    ${KTX_DIR}/lib/checkheader.c
    ${KTX_DIR}/lib/swap.c
    ${KTX_DIR}/lib/memstream.c
    ${KTX_DIR}/lib/filestream.c
    ${KTX_DIR}/lib/vkloader.c)
add_library(ktx STATIC ${KTX_SOURCES})

if (TARGET Vulkan::Vulkan)
    target_link_libraries(ktx PUBLIC Vulkan::Vulkan)
elseif (APPLE)
    target_link_libraries(ktx PUBLIC $ENV{VULKAN_SDK}/lib/libvulkan.dylib)
elseif (NOT WIN32)
    target_link_libraries(ktx PUBLIC $ENV{VULKAN_SDK}/lib/libvulkan.so)
endif()

find_package(SDL3 CONFIG QUIET HINTS "$ENV{VULKAN_SDK}")
if (NOT TARGET SDL3::SDL3)
    FetchContent_Declare(SDL3
        GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
        GIT_TAG release-3.2.10
        GIT_SHALLOW ON)
    FetchContent_MakeAvailable(SDL3)
endif()
# Dear ImGui v1.91.9b, vendored with its MIT license for reproducible offline builds.
add_library(imgui STATIC
    external/imgui/imgui.cpp external/imgui/imgui_draw.cpp
    external/imgui/imgui_tables.cpp external/imgui/imgui_widgets.cpp
    external/imgui/imgui_demo.cpp
    external/imgui/backends/imgui_impl_sdl3.cpp
    external/imgui/backends/imgui_impl_vulkan.cpp)
target_include_directories(imgui PUBLIC external/imgui)
target_compile_definitions(imgui PRIVATE VK_NO_PROTOTYPES)
target_link_libraries(imgui PUBLIC SDL3::SDL3)

find_library(Slang_LIBRARY NAMES slang slang-compiler HINTS "$ENV{VULKAN_SDK}/lib" REQUIRED)

if(WIN32)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -DVK_USE_PLATFORM_WIN32_KHR")
elseif(LINUX)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -DVK_USE_PLATFORM_WAYLAND_KHR")
endif()
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -DNOMINMAX -D_USE_MATH_DEFINES")
if(MSVC)
	SET(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /EHsc")
endif()
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/")

# Geometry and camera code can be tested without creating a Vulkan device or window.
add_library(geoinspect_core STATIC
    src/geometry/mesh/BoundingBox.cpp
    src/geometry/mesh/GeometryStore.cpp
    src/application/camera/OrbitCamera.cpp
    src/importers/stl/StlLoader.cpp)
target_include_directories(geoinspect_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_features(geoinspect_core PUBLIC cxx_std_20)
target_compile_definitions(geoinspect_core PUBLIC GLM_FORCE_RADIANS GLM_FORCE_DEPTH_ZERO_TO_ONE)
if (NOT WIN32)
    target_link_libraries(geoinspect_core PUBLIC glm::glm-header-only)
endif()

add_library(geoinspect_renderer STATIC
    src/renderer/Renderer.cpp
    src/renderer/SceneData.cpp
    src/renderer/Assets.cpp
    src/renderer/vulkan/Shader.cpp
    src/renderer/vulkan/VulkanContext.cpp
    src/renderer/pipelines/ShadowMap.cpp)
target_link_libraries(geoinspect_renderer PUBLIC geoinspect_core SDL3::SDL3 PRIVATE imgui ktx ${Slang_LIBRARY})
target_compile_definitions(geoinspect_renderer PUBLIC VK_NO_PROTOTYPES PRIVATE
    GEOINSPECT_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/src/renderer/shaders")

add_executable(${NAME}
    main.cpp
    src/application/Application.cpp
    src/application/Window.cpp
    src/application/Scene.cpp
    src/ui/EditorUi.cpp
    src/importers/gltf/GltfLoader.cpp)
target_compile_definitions(${NAME} PRIVATE GEOINSPECT_ASSET_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets")
target_link_libraries(${NAME} PRIVATE geoinspect_renderer imgui tinygltf)
if (WIN32)
    target_compile_definitions(geoinspect_renderer PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
set_target_properties(${NAME} PROPERTIES DEBUGGER_WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})

include(CTest)
if(BUILD_TESTING)
    add_executable(geoinspect_core_tests tests/CoreTests.cpp)
    target_link_libraries(geoinspect_core_tests PRIVATE geoinspect_core)
    add_test(NAME geometry_and_camera COMMAND geoinspect_core_tests
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/models/tetrahedron.stl")
    add_executable(geometry_store_tests tests/GeometryStoreTests.cpp)
    target_link_libraries(geometry_store_tests PRIVATE geoinspect_core)
    add_test(NAME geometry_store COMMAND geometry_store_tests
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/models/tetrahedron.stl")
endif()
