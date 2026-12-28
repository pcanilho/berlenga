### Changed
- Path tracer: whether the camera is under water is found once a frame, not by every pixel (`rendering/pathtracing/camera_medium_once`).
- Path tracer: indirect light under water ends in the radiance cache where caustics fall, too (`rendering/pathtracing/radiance_cache_under_caustics`). It is less noisy, and closer to a long reference.
