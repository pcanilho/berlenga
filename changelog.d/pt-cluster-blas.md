### Added
- Path tracing: RTX Mega Geometry cluster BLASes (`rendering/pathtracing/cluster_acceleration_structures`, off by default; Vulkan with VK_NV_cluster_acceleration_structure). Animated and captured surfaces are instantiated every frame from per-LOD cluster templates, with opacity micromaps on animated foliage.
- Path tracing: cluster LOD for captured copies (`rendering/pathtracing/cluster_lod`, `cluster_lod_pixel_error`, `cluster_lod_budget_mb`): each copy traces a cut of the mesh's cluster hierarchy at its screen error, under a CLAS budget. `BERLENGA_CLUSTER_LOD_STATS=1` prints what the cuts trace.
- Path tracing: with geometry streaming on, the cut traces only resident page groups and requests the finer ones it needs (Nanite-style), so a copy never shows a hole while its pages load.
- Mesh clusters: hierarchy groups fit 128 KB geometry pages; `RenderingServer.mesh_set_cluster_foliage()` builds a border-dilated hierarchy for leaf-card meshes' pages only.
- Geometry streaming: page files on disk (`rendering/streaming/geometry_page_cache`), baked and packed at export; exported games read them from the package.
