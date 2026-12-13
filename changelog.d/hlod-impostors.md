### Added
- HLOD3D bakes compact heavy meshes (trees) into octahedral impostors drawn as one MultiMesh per cell and kind; the path tracer keeps the real meshes (`HLOD3D.impostors`, on by default) (#447).
- Baked impostor atlases stream through texture streaming; originals fade out over their impostors instead of popping (`HLOD3D.impostor_fade`) (#447).
- Visibility-range fades of opaque surfaces are drawn dithered in the opaque passes in Forward+ (`rendering/visibility_range/dithered_fade`, on by default) (#447).

### Fixed
- HLOD3D.bake() builds one cell at a time and merges each mesh reduced to half the level's error, so dense meshes placed many times (forests merged without impostors) no longer exhaust memory (#447).
- `STREAMING_UV` compiles with texture streaming off, in the Compatibility renderer and in path-traced materials (#447).
