### Changed
- Path tracing: the light grid of rasterised transparents (`rendering/pathtracing/transparent_lighting`) is refreshed in a pass of its own after the trace, with its rays sorted. Cells hidden behind the scene and frames without transparents cost no rays.
