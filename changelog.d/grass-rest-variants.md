### Added
- Path tracing: grass past the rest distance traces as instances of a few shared rest blades (`render_mode rt_vertex_rest_variants`, `RenderingServer.instance_set_rt_rest_variants()`), each copy through its own rest transform, instead of a captured BLAS per tile. Blades a tile drops at rest take no TLAS row. Hits still shade every blade from its own instance data.
