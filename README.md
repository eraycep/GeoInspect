# GeoInspect

An open-source C++/Vulkan application being developed for 3D geometry inspection
and comparison in engineering and manufacturing. This first stage provides
static mesh viewing, orbit navigation, selection, and STL/glTF import. Distance,
thickness, deviation, and collision analysis are planned, not implemented yet.

## Build and run

Set `VULKAN_SDK` to an SDK with Volk, VMA and Slang, then:

```sh
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
./build/bin/GeoInspect
./build/bin/GeoInspect assets/models/tetrahedron.stl
./build/bin/GeoInspect --device 0 /path/to/part.stl
```

Without a path, the application opens the bundled rounded cube. The executable
is now `GeoInspect` (formerly `vkGarbage`). The repository directory and Git
history have not been renamed or reset. SDK libraries must be available in your
runtime library search path. CMake fetches TinyGLTF v2.9.6, GLM and (if needed)
SDL3; initial configuration requires network access.

Shaders are in `src/renderer/shaders/`. Source asset/shader paths are configured
by CMake, so launching from another working directory works within this checkout.
This is a development build, not yet a relocatable installation package.

## Controls

| Input | Action |
| --- | --- |
| Right drag outside UI | Orbit around the model target |
| Middle drag outside UI | Pan |
| Mouse wheel outside UI | Zoom |
| F | Frame all selectable objects |
| Left click | Select by bounding box |
| Left/right arrow | Cycle selection |
| Ctrl + left drag | Rotate selected object around its center |
| Escape | Exit |

Camera navigation does not alter model transforms. Objects are framed by camera
distance rather than rescaling their geometry. Near/far clipping and startup
lighting are sized to the imported bounds. The default scene no longer loads
the Suzanne demo resources or adds a demo floor.

## Import support

**STL:** ASCII (including multiple solids) and little-endian binary. Binary files
are detected by exact file size and triangle count, including headers starting
with `solid`. Coordinates and scale are preserved, without guessing units or an
up axis. Normals are recomputed from winding and corners remain separate.
Vendor color attributes are ignored. Empty, malformed, non-finite and degenerate
geometry is rejected with an error. Initial limits: 256 MiB/file and four million
triangles. Geometry currently uses float coordinates; precision handling for very
large engineering coordinate systems is future work.

**glTF/GLB:** Static triangle scenes, shared meshes, node transforms, material
colors, double-sided materials, non-indexed triangles, and generated missing
normals. Required extensions, sparse accessors, animation, skinning, morph targets,
mirrored/singular transforms, textures and transparency remain unsupported.
The renderer still uses Phong shading, not glTF metallic/roughness shading.
TinyGLTF's implementation is compiled by CMake; do not define its implementation
or stb implementation macros in application files.

STL decoding and camera tests run without a window or GPU device. The Vulkan
viewer still requires a suitable GPU. Visual validation of orbit controls,
shadows and picking should be done on the target machine.

See [architecture and next steps](docs/ARCHITECTURE.md).
