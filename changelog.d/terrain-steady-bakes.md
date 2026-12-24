### Changed
- Terrain: a walking camera bakes at most 3 ground pages a frame instead of 16. Pages for ground that moves slowly on the screen come first, and the full budget returns after a cut or a fast turn. Setting `rendering/terrain/virtual_texture/steady_bake_budget` (3; 0 turns it off).

### Added
- `RenderingServer.get_perf_feature_counters()` counts the ground pages baked and the frames with the full budget.
