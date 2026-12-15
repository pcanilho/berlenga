### Changed
- With `rendering/pathtracing/mesh_lod`, the path tracer traces each tree in a MultiMesh at the level raster draws it, with raster's thinned and grown shoots (mesh parts under MultiMesh records), instead of every shoot at the nearest tree's level.
