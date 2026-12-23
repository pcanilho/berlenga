### Added
- Path tracing: far trees on their crossed planes trace as one acceleration structure per 128 m cell (`rendering/pathtracing/mesh_lod_plane_aggregates`, with `mesh_lod`) instead of one entry per tree.

### Fixed
- Path tracing: mesh parts traced as one capture of every plant read each plant's own transform in the hit (`ASSEMBLY_MATRIX`, vertex() space).
