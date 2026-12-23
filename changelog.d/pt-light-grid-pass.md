### Added
- `rendering/pathtracing/transparent_lighting/bounce_block`: how many cells of the transparents' light grid share a ray for the sky and bounced light (2x2x2 by default).

### Changed
- Path tracing: the light grid of rasterised transparents (`rendering/pathtracing/transparent_lighting`) is refreshed in passes of its own after the trace, with its rays sorted and an eighth of the rays for the sky and bounced light. Cells hidden behind the scene cost no rays, and scenes without transparents skip it.
