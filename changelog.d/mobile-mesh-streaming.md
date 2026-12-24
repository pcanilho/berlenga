### Added

- Heavy meshes stream their detail levels on the Mobile renderer: a tree's near levels wait in a file and load inside a fixed memory budget (`rendering/streaming/mesh_levels`, on by default; `mesh_level_budget_mb`, `mesh_level_cache`, `mesh_level_cache_limit_mb`).
