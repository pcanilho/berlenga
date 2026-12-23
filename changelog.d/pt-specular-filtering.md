### Added
- Path tracing: `rendering/pathtracing/specular_filtering` (on by default) widens specular lobes by the normals a sample's footprint covers on curved geometry (geometric specular antialiasing on ray cones), as raster's screen-space roughness limiter does.

### Fixed
- Path tracing: mirror-like objects smaller than a pixel (air bubbles, drops) show their sun sparkle instead of losing it.
