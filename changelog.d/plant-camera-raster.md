### Added

- `rendering/gpu_driven/prepass_compute_raster` (off by default): the camera's depth pre-pass draws swaying plants' small triangles in a compute pass as well, both phases of its occlusion culling, trees drawn by clusters included. Needs `rendering/forward_clustered/visibility_resolve_multimesh` (#PRNUM).

### Changed

- The sun's shadow maps draw MultiMeshes split into clusters in the compute pass too (#PRNUM).
