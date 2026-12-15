### Added
- `ArrayMesh.ray_planes` / `RenderingServer.mesh_set_parts_ray_planes`: a stand-in the path tracer traces in place of a mesh's parts for far instances of a MultiMesh of it (with `rendering/pathtracing/mesh_lod`), switched per instance at four times the mesh LOD threshold. `PlantGenerator.add_ray_planes` bakes three crossed opacity-micromap planes of a plant's parts; tree far meshes with instanced shoots carry them (`TreeGenerator.ray_planes`, on). The planes carry each side's leaves and the crown's own shade (the shoots' visibility over the planes', with leaf scattering), so far crowns keep the shoots' brightness.

### Fixed
- Plant impostors and ray planes take the tree leaf shader's per-tree crown tone (and other uniforms left at their shader default), which they read as zero before.
