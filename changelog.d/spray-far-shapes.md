### Changed

- PhysXWaterSurface3D: far spray droplets (under two pixels) are 8 triangles, not 48.
- Path tracing: particle meshes use their levels of detail where `rendering/pathtracing/mesh_lod` is on, as other meshes do.
