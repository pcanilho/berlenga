### Added
- Mobile: a `MultiMesh` draws the instanced parts of its mesh (`ArrayMesh.parts`), such as the leaves of planted trees, shrubs and bamboo, as Forward+ does. They were bare branches before.
- `RenderingServer.get_perf_feature_counters()`: `mesh_parts`, `mesh_parts_drawn`, `state_records` and `state_records_left`, and the `cull_*` counters on Mobile.

### Changed
- Mobile: a `MultiMesh` of fewer than 64 instances is culled and given its level of detail per instance when it is heavy enough (`rendering/gpu_driven/multimesh_culling_min_triangles`), as on Forward+.

### Fixed
- Mobile: a single plant's instanced leaves sway with their plant instead of each about its own twig.
