### Added
- Mobile renderer: heavy meshes are drawn by clusters, only those in view and as coarse as their distance allows (`rendering/gpu_driven/cluster_culling_mobile`).

### Fixed
- Trees kept in the cluster LOD hierarchy lost their leaves at the Medium and Low quality settings.
