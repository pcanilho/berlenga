### Added
- Mobile renderer: heavy meshes are drawn by clusters, only those in view, and solid meshes only as fine as their distance needs (`rendering/gpu_driven/cluster_culling_mobile`). The clusters are kept packed, at about a third of the memory they take on desktop.

### Fixed
- Trees and other leafy meshes drawn by the cluster LOD hierarchy lost their leaves at the Medium and Low quality settings. They now draw by their own detail levels.
