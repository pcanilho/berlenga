### Added
- Path tracer: `rendering/pathtracing/path_core` 2 runs each bounce as a wavefront: the bounce rays are traced and their hits recorded, sorted by material, shaded by one compute kernel per material, then the shadow and sky rays the shading asked for are traced. Same image; off by default.
