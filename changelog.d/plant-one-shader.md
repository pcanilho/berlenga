### Changed
- `PlantGenerator`'s plants use one shader for textured and plain leaves, with a `textured` switch in the material, so a path tracer has fewer different shaders to sort its hits into. A new `rt_moving_shaders` count in the performance counters shows how many shaders the moving plants use (#1082).
