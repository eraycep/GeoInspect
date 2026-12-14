#include "importers/stl/StlLoader.hpp"
#include "application/camera/OrbitCamera.hpp"
#include <bit>
#include <algorithm>
#include <limits>
#include <cmath>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
void rejects(const std::function<void()>& action) {
    try { action(); } catch (const std::exception&) { return; }
    throw std::runtime_error("Expected rejection");
}
bool close(glm::vec3 a, glm::vec3 b, float tolerance = 0.0001f) { return glm::length(a-b) < tolerance; }
std::vector<std::uint8_t> bytes(const std::string& text) { return {text.begin(), text.end()}; }
const std::string triangle =
    "solid test\nfacet normal 0 0 -99\nouter loop\n"
    "vertex 10 20 30\nvertex 12 20 30\nvertex 10 23 30\n"
    "endloop\nendfacet\nendsolid test\n";
void putU32(std::vector<std::uint8_t>& data, std::size_t offset, std::uint32_t value) {
    for (int i = 0; i < 4; ++i) data[offset + i] = static_cast<std::uint8_t>(value >> (i * 8));
}
void putFloat(std::vector<std::uint8_t>& data, std::size_t offset, float value) {
    putU32(data, offset, std::bit_cast<std::uint32_t>(value));
}
void testStl() {
    auto mesh = StlLoader::parse(bytes(triangle));
    require(mesh.vertices.size() == 3 && mesh.indices.size() == 3, "ASCII triangle count");
    require(close(mesh.boundingBox.min,{10,20,30}) && close(mesh.boundingBox.max,{12,23,30}), "Source coordinates preserved");
    require(close(mesh.vertices[0].normal,{0,0,1}), "Normals follow vertex winding, not stale facet normals");
    require(StlLoader::parse(bytes(triangle+triangle)).vertices.size() == 6, "Multiple ASCII solids");
    std::vector<std::uint8_t> binary(134,0);
    const std::string header = "solid binary header";
    std::copy(header.begin(), header.end(), binary.begin());
    putU32(binary,80,1);
    const float points[] = {10,20,30,12,20,30,10,23,30};
    for (int i = 0; i < 9; ++i) putFloat(binary,96+i*4,points[i]);
    binary[132] = 42; // Vendor attribute data is ignored.
    auto loaded = StlLoader::parse(binary);
    require(close(loaded.boundingBox.max,mesh.boundingBox.max), "Binary/ASCII equivalence");
    require(close(loaded.vertices[0].normal,mesh.vertices[0].normal), "Binary normal reconstruction");
    auto malformed=binary;malformed.pop_back(); rejects([&]{StlLoader::parse(malformed);});
    malformed=binary;putU32(malformed,80,0xffffffff);rejects([&]{StlLoader::parse(malformed);});
    malformed=binary;putFloat(malformed,96,std::numeric_limits<float>::infinity());rejects([&]{StlLoader::parse(malformed);});
    malformed=binary;for(int i=0;i<3;++i) putFloat(malformed,108+i*4,points[i]);rejects([&]{StlLoader::parse(malformed);});
    rejects([&]{StlLoader::parse(bytes("solid empty\nendsolid empty\n"));});
    rejects([&]{StlLoader::parse(bytes(triangle.substr(0,triangle.find("endsolid"))));});
    rejects([&]{StlLoader::parse(bytes(triangle+"junk"));});
    rejects([&]{StlLoader::parse({});});
    rejects([&]{StlLoader::load("missing-test-file.stl");});
}
void testCamera() {
    OrbitCamera camera;
    const BoundingBox bounds{{10,20,30},{12,24,36}};
    camera.frame(bounds,0.4f);
    const auto target=camera.target();const float distance=camera.distance();
    require(close(target,{11,22,33}), "Camera target is bounds center");
    for(int corner=0;corner<8;++corner) {
        const glm::vec4 point(corner&1?12:10,corner&2?24:20,corner&4?36:30,1);
        auto clip=camera.projection(0.4f)*camera.view()*point;clip/=clip.w;
        require(std::abs(clip.x)<1 && std::abs(clip.y)<1 && clip.z>0 && clip.z<1,"Bounds fit portrait viewport and depth range");
    }
    camera.orbit({1.2f,0.5f});
    require(close(camera.target(),target),"Orbit target stays fixed");
    require(std::abs(glm::length(camera.position()-target)-distance)<0.0001f,"Orbit radius stays fixed");
    auto eyeBefore=camera.position();camera.pan({20,-10},720);
    require(close(camera.position()-eyeBefore,camera.target()-target),"Pan translates eye and target equally");
    camera.zoom(1);require(camera.distance()<distance,"Wheel zooms in");
    for(int i=0;i<100;++i) {camera.zoom(100);camera.orbit({100,100});}
    require(camera.distance()>0 && std::isfinite(camera.distance()),"Zoom lower bound");
    const auto view=camera.view();for(int c=0;c<4;++c)for(int r=0;r<4;++r)require(std::isfinite(view[c][r]),"Pole clamp keeps view finite");
    for(int i=0;i<100;++i) camera.zoom(-100);
    require(std::isfinite(camera.distance()),"Zoom upper bound");
    rejects([&]{camera.frame(bounds,0);});
    rejects([&]{camera.frame({{2,2,2},{1,1,1}},1);});
    rejects([&]{camera.projection(0);});
    camera.frame({{0,0,0},{0,0,0}},1);require(camera.distance()>0,"Point bounds");
    const BoundingBox box{{-1,-1,-1},{1,1,1}};
    require(box.intersectRay({0,0,3},{0,0,-1}).value()==2,"Picking bounds still work");
}
}
int main(int argc, char** argv) {
    try {
        testStl();testCamera();
        if (argc > 1) {
            const auto fixture = StlLoader::load(argv[1]);
            require(fixture.indices.size() == 12, "STL file integration");
            require(close(fixture.boundingBox.max, {20,20,20}), "STL fixture scale preserved");
        }
        std::cout<<"STL and orbit-camera checks passed\n";return 0;}
    catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
}
