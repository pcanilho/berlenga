### Added

- Path tracing: on GPUs with shader execution reordering, a bounce that the radiance cache ends never starts the surface's hit shader (`rendering/pathtracing/radiance_cache_before_hit`, off until timed on hardware). The image is the same.
- The performance report counts where first bounces go: ended before the hit shader, ended in it, too near for the cache, training it, or left out by `rendering/pathtracing/bounce_ray_rate`.
