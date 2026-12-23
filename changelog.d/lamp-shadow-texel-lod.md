### Changed
- Lamps' shadows draw each mesh no finer than a texel of their own shadow map shows, as directional shadows already did. It also holds where the camera draws full meshes (mesh LOD threshold 0), for lamps and directional lights (`rendering/mesh_lod/lod_change/shadow_texel_lod`).

### Fixed
- A lamp's cached shadow no longer keeps the mesh detail picked for the camera's distance on the frame it was drawn.
