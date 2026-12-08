### Added
- RenderingDevice callable shaders: SHADER_STAGE_CALLABLE, #[callable] sections in RD shader files, and a callable shader binding table kept beside each hit shader binding table (RenderingDevice.HitGroup.callable_shader).

### Changed
- Inline shadow rays (rendering/pathtracing/inline_shadow_rays) are off by default: traced shadow rays are faster with alpha-tested foliage.
- Path-traced shadow rays are inline ray queries by default (rendering/pathtracing/inline_shadow_rays), decided exactly as the traced any-hit; rays that meet a procedural primitive are still traced. use_simple_shadows is now its alias.
- Inline shadow rays that meet a custom shader with its own any-hit (grass, leaves, cut-outs) run that shader's any-hit code as a callable shader and stay inline (rendering/pathtracing/inline_shadow_callables).
- Path-traced shadow rays stop at opaque surfaces during traversal, with no any-hit code: only surfaces that let no light through are marked opaque, and opacity micromaps now also act on shadow rays (rendering/pathtracing/opaque_shadow_traversal).
- Path-traced light samples that would add nothing even unshadowed (a lamp behind the surface) trace no shadow ray (rendering/pathtracing/shadow_ray_skip_unlit).
- The path tracer's shadow rays for haze, water and gas in-scattering, the transparent light cache and subsurface exits can be inline too (rendering/pathtracing/raygen_inline_shadows, off by default).
- The path tracer's closest hit shader traces its light samples' shadow rays from one place, about halving its size (rendering/pathtracing/shadow_single_site).
- The path tracer's closest hit shader traces those shadow rays at its end, once the surface and its material are no longer needed, so far less is kept across them; the path state waits in the payload meanwhile (rendering/pathtracing/shadow_resolve_at_end).
- The shader that runs a custom material's shadow test for an inline shadow ray now inverts the object's transform itself, so less is kept across the call (rendering/pathtracing/shadow_call_compact).
- With no procedural or swept-sphere caster in the scene, the path tracer's hit shaders are built without the traced fallback for inline shadow rays (rendering/pathtracing/shadow_fallback_elision).

### Fixed
- The path tracer traces TerrainMaterial3D and other shaders whose only discards are for baking or the camera cut-out as opaque: they ran their whole material as an any-hit on every ray (rendering/pathtracing/ignore_raster_only_discards).
- The volumetric fog's ray-query shadows now tint premultiplied-alpha casters as the path tracer does.
