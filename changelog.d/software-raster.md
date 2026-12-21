### Added
- Software rasterizer for small triangles: with `rendering/gpu_driven/software_raster` (off by default) and the visibility resolve on, the camera's prepass rasterizes clusters of static opaque meshes whose triangles are small on screen in compute, as Nanite does.

### Fixed
- The visibility resolve now takes meshes drawn by clusters, and compiles again for materials since mesh parts landed.
