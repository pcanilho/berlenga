### Changed

- Path tracing: bounces that hit the next surface after a very short way, as among grass and leaves, end in smaller cells of the radiance cache instead of being shaded in full (`rendering/pathtracing/radiance_cache_fine_levels`, 3).

### Fixed

- The performance report's share of radiance cache cells with enough samples read a packed count as a plain number.
