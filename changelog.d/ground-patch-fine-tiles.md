### Changed
- Terrain: the ground `GroundSurface3D` draws round a character uses its fine triangles only on the square metres with prints, water, wind ripples, open drying cracks or rock ledges, and large ones where the ground is even and bare: 168,000 triangles instead of 1,083,000 on rolling ground. Settings `ground/patch/fine_triangles_where_marked` and `ground/patch/large_triangles_where_even` (on).

### Added
- `RenderingServer.mesh_surface_set_index_count()` draws only the first part of a surface's index buffer, for meshes whose triangle count changes at run time.

### Fixed
- Terrain: the steep walls of footprints in soil no longer take the rock layer (dark strokes inside prints).
