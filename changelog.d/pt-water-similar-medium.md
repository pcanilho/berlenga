### Changed
- Path tracing: a path scatters once in water with the water's own phase function and then goes on in a similar medium with far fewer events (`rendering/pathtracing/medium_max_scatter_events`, now 1, was -1). Water comes closer to a long reference or level with it, with less noise and fewer rays.

### Fixed
- Path tracing: with that limit, the bed and what stands under water came out too dark, and so did water made with StandardMaterial3D.
