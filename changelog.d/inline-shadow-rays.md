### Changed
- Path-traced shadow rays are inline ray queries by default (rendering/pathtracing/inline_shadow_rays), decided exactly as the traced any-hit; rays that meet a custom shader's hit group or a procedural primitive are still traced. use_simple_shadows is now its alias.

### Fixed
- The volumetric fog's ray-query shadows now tint premultiplied-alpha casters as the path tracer does.
