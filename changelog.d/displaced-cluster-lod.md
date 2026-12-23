### Changed

- `rendering/streaming/raster_pixel_error` defaults to 0.25, the error the cluster LOD allows without streaming, and is divided by the instance's `lod_bias`.

### Fixed

- Large meshes with no LODs whose material builds their shape in `vertex()` (heightfield grids, water, snow, cloth) are no longer simplified by the cluster LOD, which collapsed them. `RenderingServer.mesh_set_cluster_lod(mesh, true)` keeps the LOD for a mesh the material only sways.
