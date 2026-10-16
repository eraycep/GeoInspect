# vkGarbage
Vulkan graphics engine developed for learning purposes.

TinyGLTF v2.9.6 is fetched and compiled by CMake (network access is needed on
the first configure). Its bundled JSON and stb image dependencies are included.
To implement glTF loading, include `<tiny_gltf.h>` and use
`tinygltf::TinyGLTF::LoadASCIIFromFile` for `.gltf` or `LoadBinaryFromFile`
for `.glb`. Check the returned status and warning/error strings before using
the model. Do not define `TINYGLTF_IMPLEMENTATION`, `STB_IMAGE_IMPLEMENTATION`,
or `STB_IMAGE_WRITE_IMPLEMENTATION` in application files: the library target
already compiles these.

`GltfLoader::load(path, assets)` imports static triangle scenes from `.gltf`
and `.glb` and returns render objects. It supports shared meshes, node hierarchy
transforms, float positions/normals, float or normalized unsigned UVs, all three
unsigned index widths, and non-indexed triangles. Missing normals are generated
per face. Imported transforms convert glTF's Y-up space to the renderer's Y-down
space using a 180-degree rotation about X; editable transforms apply afterward.
Material base colors are imported; metallic/roughness are stored but the current
shader still uses Phong lighting.

This first version rejects sparse accessors, required extensions, animation,
skinning, morph targets, mirrored/singular transforms, textured materials,
and transparency. Load before rendering starts. The
startup scene imports `assets/roundedCube.glb` at 0.1 scale above the floor.
Double-sided materials are supported by the unculled pipelines and back-face
normal flipping in the fragment shader.
