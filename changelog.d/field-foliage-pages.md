### Changed
- Vegetation: plant fields flag their leaf-card and ranged meshes for foliage cluster pages. `mesh_set_cluster_foliage()` on a mesh that already has surfaces now reads them back asynchronously instead of stalling every frame in flight.
