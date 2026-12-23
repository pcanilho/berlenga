### Changed

- Path tracing: grass tiles that are off screen and too small to matter stay out of the ray tracing scene, and far tiles whose blades are under `rendering/pathtracing/tiny_far_cull_pixels` are traced for camera rays only.
