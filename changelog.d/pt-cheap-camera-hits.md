### Added

- Shader built-ins `RAY_CHEAP_HIT` and `NEEDS_FULL_HIT`: a material can give the path tracer's camera rays a cheaper build of itself and send the hits it cannot shade to the whole shader (`rendering/pathtracing/cheap_camera_hits`, on).

### Changed

- Path tracing: ground read from its virtual texture is shaded without the layer blend's code; hits a page cannot serve still get the whole blend.

### Fixed

- Path tracing: surfaces no longer go missing for a while when a new material arrives just as the path tracer changes its pipeline variant.
