### Changed

- Path tracing: with DLSS Ray Reconstruction, half of the samples a frame light what their first bounce hits (`rendering/pathtracing/bounce_ray_rate`, now 0.5). 1.0 brings back the light of every sample. Without it, or with more than 4 samples a pixel, every sample still does.
