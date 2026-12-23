### Changed
- Path tracing: the points on glowing surfaces that light rays go to are drawn once a frame before the trace, not again at every hit. Same light, less work for each hit; `rendering/pathtracing/emissive_light_pool`, on (#749).
