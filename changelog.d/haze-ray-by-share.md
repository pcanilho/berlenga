### Changed
- Path tracing: light on thin haze traces its shadow ray only as often as its share of the picture asks, with the average image exact. `rendering/pathtracing/haze_ray_by_share` turns it off.
