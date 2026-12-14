# Architecture

The first refactor creates modules for existing responsibilities, without empty
folders for features that do not exist yet.

```text
src/
  application/           Startup, SDL window/input, scene and object transforms
    camera/              CPU-only orbit camera
  geometry/mesh/         CPU vertices, mesh data and bounds
  importers/
    stl/                 CPU-only ASCII/binary STL parser
    gltf/                Existing glTF parser and asset registration
  renderer/              GPU assets, frame scheduling, descriptors, scene packing
    vulkan/              Device/surface/allocator, shader compilation, Vulkan checks
    pipelines/           Shadow pass
    shaders/             Slang source and shared GPU layouts
  ui/                    ImGui editor and backend integration
 tests/                  CPU import/camera regression tests
```

`geoinspect_core` contains bounds, STL decoding and the orbit camera. It has no
Vulkan or SDL API dependency. `geoinspect_renderer` contains GPU ownership and
rendering; `GeoInspect` coordinates input, scene state, imports, and UI.

`Scene` no longer knows the GPU buffer ABI. `renderer/SceneData` converts scene
state into `GPUObject`, `GPUMaterial` and `FrameData`. `Assets` handles GPU uploads
and resource lifetime; shader compilation belongs to pipeline creation. The
shared `MeshData`/`MeshVertex` types let STL parsing be tested without GPU uploads.
Rendering, shadows and bounding-box picking use the same object matrix.

The renderer still coordinates swapchain, frame resources and the ImGui backend.
These can be extracted into dedicated owners when their complexity warrants it;
this refactor does not introduce an abstract backend hierarchy for one backend.
The OBJ helper and KTX upload path remain in `Assets`; glTF still registers GPU
assets directly. These are explicit remaining boundaries to clean up.

## Next steps

1. Retain imported CPU geometry in a document/geometry store, separate from GPU
   assets, with explicit units, source metadata and stable instance identifiers.
   Keep measurement coordinates separate from any display origin rebasing.
2. Add a CPU BVH and triangle picking, with brute-force reference tests. Current
   selection uses bounds and is not a surface measurement.
3. Add point-to-point measurements and section planes; define tolerances and
   coordinate conventions before introducing engineering analysis.
4. Import reference and measured models, support alignment, then implement a
   CPU distance reference and GPU acceleration. Test error bounds, signed-distance
   assumptions and open/non-manifold input behavior.
5. Add analysis and benchmark folders alongside actual implementations. GPU
   acceleration does not by itself establish measurement accuracy.

STL reference: [Library of Congress format description](https://www.loc.gov/preservation/digital/formats/fdd/fdd000505.shtml).
