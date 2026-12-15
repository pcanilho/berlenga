### Added
- TerrainMaterial3D: runtime virtual texturing (`rendering/terrain/virtual_texture/*`): the ground's layers are blended once into compressed pages around the camera, with side-projected pages for cliffs, GPU page feedback and per-frame `reads` for in-launch A/B.
- Path tracing: terrain bounces read the virtual texture pages only (`rendering/terrain/virtual_texture/bounce_pages_only`).
- RenderingServer: `scenario_bake_material_prepare()` compiles the material bake pass's pipelines with each material's others, and `scenario_bake_material_is_ready()` says whether a bake would wait for one; the terrain virtual texture bakes only once they are ready, so the first bakes never stall a frame on a compile.

### Changed
- TerrainMaterial3D: the cliff relief's two normals and its ledge shadow each run from one call site, and the layers share their tone and clod terms, about a third less ground fragment shader code in all.
