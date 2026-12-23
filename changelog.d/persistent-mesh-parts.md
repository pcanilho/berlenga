### Changed

- Path tracing persistent instances: mesh parts under MultiMesh records (`Mesh.parts`) keep their slots while they rest, instead of being gathered and written every frame. Images are unchanged.
- Path tracing persistent instances: an edited mesh, a tet cage or micromap that lands and a shader that finishes compiling no longer make every slot be written again, only those tracing that mesh. Images are unchanged.
- Path tracing: MultiMeshes of one tet-caged mesh share its geometry rows.

### Fixed

- Path tracing persistent instances with `rendering/pathtracing/mesh_lod`: mesh parts that had nothing to draw at their distance stayed missing when the camera moved closer.
