### Fixed
- `StreetWater3D`: after a new `resolution`, `cell` or frame, `get_depth_at()` no longer reads a map of the old window (#819).
- `GPUParticlesCollisionHeightField3D`: the cached still layer is not kept while a mesh in it has no buffers loaded yet, which left a hole in the collision (#819).
- Path tracing: the cache resolve takes a GPU timestamp only in timed frames (#819).
