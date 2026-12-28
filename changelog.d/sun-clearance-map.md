### Changed
- Path tracing: haze lit by the sun sends no shadow ray from points above everything that could shade them, with the same picture to the bit. `rendering/pathtracing/sun_clearance_map` turns it off.
