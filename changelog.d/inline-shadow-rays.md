### Added
- RenderingDevice callable shaders: SHADER_STAGE_CALLABLE, #[callable] sections in RD shader files, and a callable shader binding table kept beside each hit shader binding table (RenderingDevice.HitGroup.callable_shader).

### Changed
- Path-traced shadow rays are inline ray queries by default (rendering/pathtracing/inline_shadow_rays), decided exactly as the traced any-hit; rays that meet a procedural primitive are still traced. use_simple_shadows is now its alias.
- Inline shadow rays that meet a custom shader with its own any-hit (grass, leaves, cut-outs) run that shader's any-hit code as a callable shader and stay inline (rendering/pathtracing/inline_shadow_callables).

### Fixed
- The volumetric fog's ray-query shadows now tint premultiplied-alpha casters as the path tracer does.
