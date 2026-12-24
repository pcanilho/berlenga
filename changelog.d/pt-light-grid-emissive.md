### Fixed
- Path tracing: small bright emissive surfaces no longer leave spots on glass, fences and particles lit by the transparents' light grid. The grid samples them as lights (with `rendering/pathtracing/emissive_light_pool`, on by default).
