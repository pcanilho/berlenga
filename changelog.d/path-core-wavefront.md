### Added
- Path tracer: `rendering/pathtracing/path_core` 2 runs each bounce as a wavefront: the bounce rays are traced and their hits recorded, sorted by material, shaded by one compute kernel per material, then the shadow and sky rays the shading asked for are traced. Same image; off by default.
- Path tracer: `rendering/pathtracing/path_core` 1 and 2 run a pool of whole rows through every pass at a time, so the path state buffer holds a pool of up to 262144 paths instead of the whole frame (60 MB and 143 MB at most).
