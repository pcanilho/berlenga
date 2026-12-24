### Added

- Path tracing: `rendering/pathtracing/opacity_micromap_2state_shadow_footprint` lets light shadow rays skip the alpha test of leaf cut-outs where a pixel is wider than the given size. Off by default.

### Changed

- Path tracing: shadow rays test a custom leaf shader's cut-out by its albedo texture alone when the shader says that is all it does (`rt_opacity_albedo`), instead of running its whole material. `rendering/pathtracing/albedo_opacity_any_hit`, on by default.
