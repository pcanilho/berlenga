### Added
- Path tracing: with shader execution reordering, shadow rays that filter through grass blades and leaves run in groups of their own, so the other rays do not wait for them (`rendering/pathtracing/ser_thin_shadow_hint`, on). It applies to inline shadow rays, and to traced ones with `rendering/pathtracing/thin_shadow_light_by_material` off. The image is the same.
