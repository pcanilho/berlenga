### Changed
- Path tracing: a hit works out where its point was last frame once and shares it (motion vector, light reuse, Ray Reconstruction guides), in place of up to four times, so hit shaders are up to a fifth shorter. `rendering/pathtracing/hit_motion_once` turns it off.
