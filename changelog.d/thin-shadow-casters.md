### Added

- Path tracing: grass blades and herb leaves are opaque to the ray tracing hardware, and a quarter of the shadow rays still measures the light they let through (`render_mode rt_thin_caster`, `rendering/pathtracing/thin_shadow_ray_share`, 0.25; 0 at start-up is the old way).
