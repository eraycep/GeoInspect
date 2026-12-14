#include "importers/stl/StlLoader.hpp"
#include <array>
#include <bit>
#include <cmath>
#include <fstream>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string>

namespace {
constexpr std::size_t maxFileBytes = 256 * 1024 * 1024;
constexpr std::size_t maxTriangles = 4'000'000;
[[noreturn]] void fail(const std::string& reason) { throw std::runtime_error("STL: " + reason); }
std::uint32_t readU32(const std::uint8_t* p) {
    return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) |
        (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24);
}
float readFloat(const std::uint8_t* p) { return std::bit_cast<float>(readU32(p)); }
void appendTriangle(MeshData& mesh, const std::array<glm::vec3, 3>& points) {
    if (mesh.indices.size() / 3 >= maxTriangles) fail("triangle limit exceeded (4 million)");
    for (auto p : points)
        for (int axis = 0; axis < 3; ++axis)
            if (!std::isfinite(p[axis])) fail("non-finite vertex coordinate");
    const auto normal = glm::cross(glm::dvec3(points[1]) - glm::dvec3(points[0]),
                                   glm::dvec3(points[2]) - glm::dvec3(points[0]));
    const double length = glm::length(normal);
    if (!(length > 0) || !std::isfinite(length)) fail("degenerate triangle at index " + std::to_string(mesh.indices.size() / 3));
    for (auto point : points) {
        mesh.indices.push_back(static_cast<std::uint32_t>(mesh.vertices.size()));
        mesh.vertices.push_back({point, glm::vec3(normal / length), {0,0}});
        mesh.boundingBox.min = glm::min(mesh.boundingBox.min, point);
        mesh.boundingBox.max = glm::max(mesh.boundingBox.max, point);
    }
}
void expect(std::istream& input, const char* expected) {
    std::string token;
    if (!(input >> token) || token != expected) fail(std::string("expected '") + expected + "'");
}
glm::vec3 readVector(std::istream& input) {
    glm::vec3 value;
    if (!(input >> value.x >> value.y >> value.z)) fail("invalid or incomplete numeric vector");
    for (int i = 0; i < 3; ++i) if (!std::isfinite(value[i])) fail("non-finite numeric vector");
    return value;
}
}

MeshData StlLoader::parse(std::span<const std::uint8_t> bytes) {
    if (bytes.empty() || bytes.size() > maxFileBytes) fail("empty file or file exceeds 256 MiB");
    MeshData mesh;
    mesh.boundingBox = {glm::vec3(std::numeric_limits<float>::infinity()),
                        glm::vec3(-std::numeric_limits<float>::infinity())};
    // Size/count detection is authoritative: binary headers may also begin with "solid".
    if (bytes.size() >= 84) {
        const auto count = readU32(bytes.data() + 80);
        if (std::uint64_t(count) * 50 + 84 == bytes.size()) {
            if (count == 0 || count > maxTriangles) fail("invalid binary triangle count");
            mesh.vertices.reserve(std::size_t(count) * 3);
            mesh.indices.reserve(std::size_t(count) * 3);
            for (std::size_t i = 0; i < count; ++i) {
                const auto* record = bytes.data() + 84 + i * 50;
                std::array<glm::vec3, 3> points;
                for (int vertex = 0; vertex < 3; ++vertex)
                    for (int axis = 0; axis < 3; ++axis)
                        points[vertex][axis] = readFloat(record + 12 + vertex * 12 + axis * 4);
                // Stored normals may be stale; recompute them. Vendor attribute/color bytes are ignored.
                appendTriangle(mesh, points);
            }
            return mesh;
        }
    }
    // Non-text bytes indicate a malformed/truncated binary file, not ASCII STL.
    for (auto byte : bytes)
        if (byte == 0 || (byte < 32 && byte != '\t' && byte != '\r' && byte != '\n'))
            fail("binary triangle count does not match file length");
    std::istringstream input(std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
    input.imbue(std::locale::classic());
    std::string token, name;
    while (input >> token) {
        if (token != "solid") fail("expected ASCII solid or valid binary STL");
        std::getline(input, name);
        bool closed = false;
        while (input >> token) {
            if (token == "endsolid") { std::getline(input, name); closed = true; break; }
            if (token != "facet") fail("expected facet or endsolid");
            expect(input, "normal");
            readVector(input); // Recompute from geometry to ensure consistency with winding.
            expect(input, "outer"); expect(input, "loop");
            std::array<glm::vec3, 3> points;
            for (auto& point : points) { expect(input, "vertex"); point = readVector(input); }
            expect(input, "endloop"); expect(input, "endfacet");
            appendTriangle(mesh, points);
        }
        if (!closed) fail("missing endsolid");
    }
    if (mesh.vertices.empty()) fail("file contains no triangles");
    return mesh;
}

MeshData StlLoader::load(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input) fail("cannot open " + path.string());
    const auto size = input.tellg();
    if (size <= 0 || size > static_cast<std::streamoff>(maxFileBytes)) fail("empty file or file exceeds 256 MiB");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    input.seekg(0);
    if (!input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
        fail("could not read " + path.string());
    try { return parse(bytes); }
    catch (const std::exception& error) { throw std::runtime_error(path.string() + ": " + error.what()); }
}
