/* Copyright (c) 2025-2026, Sascha Willems
 * SPDX-License-Identifier: MIT
 */
#include "application/Application.hpp"
#include <charconv>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <string>
#include <string_view>

int main(int argc, char* argv[])
{
    try {
        std::uint32_t deviceIndex = 0;
        std::filesystem::path model;
        for (int i = 1; i < argc; ++i) {
            const std::string_view argument(argv[i]);
            if (argument == "--help" || argument == "-h") {
                std::cout << "Usage: GeoInspect [--device INDEX] [model.stl|model.gltf|model.glb]\n"
                    "Right drag: orbit; middle drag: pan; wheel: zoom; F: frame model.\n"
                    "Left click: select; Ctrl+left drag: rotate selected object.\n"
                    "STL coordinates are preserved; STL does not specify units or an up axis.\n";
                return EXIT_SUCCESS;
            }
            if (argument == "--device") {
                if (++i >= argc) throw std::invalid_argument("--device requires an index");
                const std::string_view value(argv[i]);
                const auto result = std::from_chars(value.data(), value.data() + value.size(), deviceIndex);
                if (result.ec != std::errc{} || result.ptr != value.data() + value.size())
                    throw std::invalid_argument("Invalid device index");
            } else {
                if (argument.starts_with('-')) throw std::invalid_argument("Unknown option: " + std::string(argument));
                if (!model.empty()) throw std::invalid_argument("Provide one model path");
                model = argument;
            }
        }
        Application application(deviceIndex, model);
        return application.run();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
