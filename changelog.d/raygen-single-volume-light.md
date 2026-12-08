### Changed
- Path tracer: the light sample for a point in gas, haze or water is taken from one place in the ray generation shader instead of one copy per medium (smaller shader, fewer spilled registers, same image), `rendering/pathtracing/raygen_single_volume_light`.
