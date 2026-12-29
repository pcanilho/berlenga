### Changed
- Path tracing: haze lit by the sun sends no shadow ray from points above everything that could shade them, with the same picture to the bit. `rendering/pathtracing/sun_clearance_map` turns it off.

### Fixed
- `LeafFall3D` and `SeedDown3D` report the bounds of the leaves and seeds in the air instead of a box 20 km high.
