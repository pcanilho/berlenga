### Added
- `rendering/pathtracing/raster_first_hit` (off by default): a raster depth pre-pass bounds path traced camera rays from the front, so traversal skips the space and foliage in front of the first surface; same image, misses retrace from the camera. `RT_RASTER_FIRST_HIT=0/1` overrides it.
