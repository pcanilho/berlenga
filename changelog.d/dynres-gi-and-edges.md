### Changed
- Dynamic resolution now also covers the ray-traced GI tier and full-resolution SDFGI and VoxelGI, which previously held the frame at full size.

### Fixed
- Dynamic resolution: screen-space ambient occlusion and indirect light no longer read leftover texels along the rendered part's right and bottom edges.
