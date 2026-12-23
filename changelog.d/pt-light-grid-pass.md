### Added
- `rendering/pathtracing/transparent_lighting/bounce_block`: how many cells of the transparents' light grid share a ray for the sky and bounced light (one ray a cell by default).

### Changed
- Path tracing: the light grid of rasterised transparents (`rendering/pathtracing/transparent_lighting`) is refreshed in passes of its own after the trace, with its rays sorted. Cells hidden behind the scene cost no rays, and scenes without transparents skip it.
