### Added
- TerrainMaterial3D: runtime virtual texturing (`rendering/terrain/virtual_texture/*`): the ground's layers are blended once into compressed pages around the camera, with side-projected pages for cliffs, GPU page feedback and per-frame `reads` for in-launch A/B.
- Path tracing: terrain bounces read the virtual texture pages only (`rendering/terrain/virtual_texture/bounce_pages_only`).

### Changed
- TerrainMaterial3D: the cliff relief's two normals and its ledge shadow each run from one call site, and the layers share their tone and clod terms, about a third less ground fragment shader code in all.
