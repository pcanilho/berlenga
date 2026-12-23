### Added

- Meshes made with `ARRAY_FLAG_USE_DYNAMIC_UPDATE` and moved with `surface_update_vertex_region()` now have motion vectors, in the rasterizer and the path tracer, and the path tracer refits them instead of building them anew.

### Fixed

- `PhysXCloth3D` and `SoftBody3D` no longer smear under TAA, the temporal upscalers and the path tracing denoisers: their own movement was missing from the motion vectors.
- Headless: a mesh surface's updated vertices, attributes, skin and indices are read back as set. They kept their first values.
