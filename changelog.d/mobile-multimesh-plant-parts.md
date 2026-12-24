### Added
- Mobile: a `MultiMesh` draws the instanced parts of its mesh (`ArrayMesh.parts`), such as the leaves of planted trees, shrubs and bamboo, as Forward+ does. They were bare branches before.
- `RenderingServer.get_perf_feature_counters()`: `mesh_parts`, `mesh_parts_drawn`, `state_records`, `state_records_whole` and `state_records_left`, and the `cull_*` counters on Mobile.

### Changed
- Mobile: a `MultiMesh` of fewer than 64 instances is culled and given its level of detail per instance when it is heavy enough (`rendering/gpu_driven/multimesh_culling_min_triangles`), as on Forward+.

### Fixed
- Mobile: a single plant's instanced leaves sway with their plant instead of each about its own twig.
- Mobile: far depth of field no longer blurs what is in focus in front of it, such as leaves against the sky. Near blur spreads over what is behind it, as on Forward+.
- `RenderingServer.get_perf_feature_counters()`: the instance state counters add up every view of a frame, and the culling counters on Mobile stand for its largest view, as on Forward+.
