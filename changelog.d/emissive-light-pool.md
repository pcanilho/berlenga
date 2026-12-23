### Changed
- Path tracing: the points on glowing surfaces that light rays go to are drawn once a frame before the trace, not again at every hit. Same light, less work for each hit; `rendering/pathtracing/emissive_light_pool`, on (#749).
- Path tracing: a glowing surface's triangles are picked by the light they send. Meshes with uneven triangles, such as light strips joined into one, were noisy and could come out too dark (#749).
