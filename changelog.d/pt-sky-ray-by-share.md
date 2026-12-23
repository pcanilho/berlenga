### Added
- Path tracing: `rendering/pathtracing/sky_ray_by_share` (on) traces the sky's visibility ray at the surface the camera sees only as often as its share of the point's light calls for: always in the shade, seldom in the sun. The average image is unchanged.
