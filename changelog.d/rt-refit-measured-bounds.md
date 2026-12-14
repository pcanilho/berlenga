### Fixed
- Path tracing: a dynamic BLAS refitted under dynamic BLAS compaction is rebuilt once the bounds of its captured points grow past `rendering/pathtracing/dynamic_refit_area_ratio`, not only its instance AABB. Simulated hair (a fixed custom AABB) whose first build ran before the solver's first step kept a collapsed tree for good, and every ray tested nearly every strand.
- Path tracing: a bounds rebuild of an item larger than `dynamic_blas_build_triangle_budget` runs as the frame's first build instead of never.
