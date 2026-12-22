### Fixed
- Mesh cluster builds (cluster culling, cluster LOD, software raster vertex lists) now attach on every frame, including frames that draw no 3D. Before, a loading screen with 3D off held every build, and the scene's cluster buffers then arrived during the first measured frames. This read as video memory that kept growing.

### Added
- `RenderingServer.RENDERING_NOT_READY_MESH_CLUSTER_BUILDS`: meshes still building their clusters. The landscape bench waits for it before its shots (`--cluster-wait=S`).
