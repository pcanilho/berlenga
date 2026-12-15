### Added
- Mesh parts draw under MultiMesh records, with `ASSEMBLY_MATRIX` and `ASSEMBLY_CUSTOM` in spatial shaders (#537).
- `ArrayMesh.parts_thinning` and `RenderingServer.mesh_set_parts_thinning()` thin a mesh's part records with distance (#537).
- `MultiMesh.rt_merged` keeps a part's merged path-traced structure when saved (#537).

### Changed
- Generated far trees draw their shoots as instanced parts, using far less memory (#537).
