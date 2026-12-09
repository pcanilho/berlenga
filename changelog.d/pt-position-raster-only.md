### Added
- Spatial render mode `rt_position_raster_only`: a shader that writes POSITION only outside the path tracer (camera-facing strand ribbons) is traced as world geometry instead of drawn over the traced frame as a screen overlay. Strand hair uses it, so bound and simulated hair shows in path-traced frames again.
