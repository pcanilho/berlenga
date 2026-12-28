### Added
- Mobile: temporal upscaling. `Viewport.SCALING_3D_MODE_GSR2` (Snapdragon GSR 2, on any GPU) and `SCALING_3D_MODE_METALFX_TEMPORAL` (Apple), with motion vectors for what moves by itself and with dynamic resolution (#1216).
- `RenderingServer.get_perf_feature_counters()` counts `temporal_upscales`, `object_motion_draws` and `object_motion_listed` (#1216).
### Changed
- Mobile: `SCALING_3D_MODE_FSR2` uses GSR 2 in place of bilinear scaling (#1216).
### Fixed
- Mobile: motion vectors of a new, teleported or reset object no longer start from its old place, and those of materials that move with `TIME` count that movement (#1216).
