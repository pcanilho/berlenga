### Fixed

- Path tracing: a MultiMesh with neither colours nor custom data, traced with a `ShaderMaterial`, could lose the GPU device while a tet cage was animated in the same frame (with `rendering/pathtracing/tet_cages`, or without it once plants pass `rendering/pathtracing/vertex_capture_memory_budget_mb`). Its hits read an address from a table word that nobody had written.
