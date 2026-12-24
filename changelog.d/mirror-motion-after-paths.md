### Changed
- Path tracing with Ray Reconstruction: the motion of what a mirror reflects is worked out after the pixel's paths, not in every hit shader. Hit shaders are 12% smaller and read memory 25% less.
