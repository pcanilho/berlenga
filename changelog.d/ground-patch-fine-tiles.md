### Changed
- Terrain: the ground `GroundSurface3D` draws round a character uses its fine triangles only on the square metres with prints, water, wind ripples or rock ledges, a third of the triangles on bare ground. Setting `ground/patch/fine_triangles_where_marked` (on).

### Added
- `RenderingServer.mesh_surface_set_index_count()` draws only the first part of a surface's index buffer, for meshes whose triangle count changes at run time.
