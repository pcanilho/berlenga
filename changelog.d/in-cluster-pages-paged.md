### Changed
- Spatial shaders: `IN_CLUSTER_PAGES` is now true in Forward+ draws that take streamed page clusters (paged mesh shading variants), so the plant shader leaves its leaf cards unshrunk there; paged MultiMesh copies read the MultiMesh cull's visible list through one accessor.
