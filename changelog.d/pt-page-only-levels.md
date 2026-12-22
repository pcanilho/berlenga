### Changed
- Path tracing: with `rendering/streaming/release_mesh_buffers`, copies traced at cached cluster LOD levels built from geometry pages no longer keep their mesh's vertex and attribute buffers resident, so streamed surfaces that are only traced from pages can release them.
