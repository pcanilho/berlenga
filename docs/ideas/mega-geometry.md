# RTX Mega Geometry: cluster acceleration structures for animated plants

The problem is in [animated-foliage-ray-tracing.md](animated-foliage-ray-tracing.md). Wind-animated surfaces are
vertex-captured, and each capture refits or rebuilds a BLAS. The refits share a per-frame budget
(`rendering/pathtracing/dynamic_blas_update_triangle_budget` 1.5 M, `dynamic_blas_max_operations` 2000), and an item
may wait up to `dynamic_max_stale_frames` (30). With tens of millions of swaying bamboo triangles, most plants moved in
the path tracer only every 30 frames, and the PT wind loop showed the jumps. Paulo wants every frame, with no
staleness (4 Dec). [tetrahedral-cages.md](tetrahedral-cages.md) is the cross-vendor route. This note covers the NVIDIA
route on Vulkan.

## Sources

- Vulkan extension proposals and reference pages:
  [VK_NV_cluster_acceleration_structure](https://docs.vulkan.org/features/latest/features/proposals/VK_NV_cluster_acceleration_structure.html),
  [VK_NV_partitioned_acceleration_structure](https://docs.vulkan.org/features/latest/features/proposals/VK_NV_partitioned_acceleration_structure.html),
  [vkGetClusterAccelerationStructureBuildSizesNV](https://docs.vulkan.org/refpages/latest/refpages/source/vkGetClusterAccelerationStructureBuildSizesNV.html),
  [VkClusterAccelerationStructureBuildTriangleClusterTemplateInfoNV](https://docs.vulkan.org/refpages/latest/refpages/source/VkClusterAccelerationStructureBuildTriangleClusterTemplateInfoNV.html).
  GLSL: `GL_NV_cluster_acceleration_structure` (`gl_ClusterIDNV`, `rayQueryGetIntersectionClusterIdNV`), in the
  fork's glslang since vulkan-sdk-1.4.335.
- NVIDIA RTX Mega Geometry Vulkan samples
  ([announcement](https://developer.nvidia.com/blog/nvidia-rtx-mega-geometry-now-available-with-new-vulkan-samples)):
  - `vk_animated_clusters`: every vertex of many meshes deforms every frame, and each frame instantiates cluster
    templates into CLAS, then builds one cluster BLAS per instance. Read for this note: `renderer_raytrace_clusters.cpp`
    (templates built once per geometry, `INSTANTIATE_TRIANGLE_CLUSTER` with explicit destinations each frame,
    `BUILD_CLUSTERS_BOTTOM_LEVEL` after it, `allowClusterAccelerationStructure` on the ray tracing pipeline), and
    `render_raytrace_clusters.rchit.glsl` (`gl_ClusterIDNV`). Defaults: 64 triangles and 64 vertices a cluster,
    lossless positions (`positionTruncateBits` 0). Its non-dedicated mode builds clusters straight from the mesh's
    32-bit index buffer with the whole vertex buffer as input, which is what the fork does.
  - `vk_tessellated_clusters`: per-frame generated geometry, rebuilt every frame.
  - `vk_lod_clusters`: continuous cluster LOD with streaming (also drawn in raster with mesh shaders).
  - `vk_partitioned_tlas`: 100k+ physics objects; only touched partitions rebuild.
- Microsoft, [DXR clustered geometry and partitioned TLAS preview](https://devblogs.microsoft.com/directx/clas-ptlas-preview/)
  (28 Oct 2026), the same model cross-vendor on D3D12. Numbers from its sandbox (RX 9070, flagged as not
  representative of games): animated AS memory 6,794 MiB → 244 MiB; per-frame AS build 788 ms → 3.11 ms; trace
  72.6 → 9.27 ms. Clusters cannot be refitted: the animated flow is templates built once, positions written by a
  compute pass, templates instantiated into CLAS, then a cluster BLAS. Domino PTLAS: full TLAS rebuild 2.88 ms → 0.79
  ms with 4,702 localized writes.
- OptiX 9 (NVIDIA blog): cluster templates make the rebuild about an order of magnitude faster than a flat triangle
  GAS, and the GAS/IAS step 10 to 100 times faster since leaves are clusters.
- Alan Wake 2, 1.2.8 (TechSpot, Tom's Hardware): Mega Geometry reworks the BVH for swaying vegetation and tessellated
  surfaces, which now animate in the path tracer instead of lagging. On a 4090 at 4K DLSS Quality: about 1 GB less
  VRAM, 13% faster.
- Unreal Engine NvRTX (`nvrtx-5.4_zorah_experimental` and later): cluster BLAS for Nanite in path tracing; Gears of War:
  E-Day ships it for full-detail Nanite ray tracing. RTX Mega Geometry 2.0 (Sept 2026) adds streamed continuous-LOD
  clusters under a memory budget.
- Real-time Path Tracing of Massive Dynamic Foliage (van Antwerpen, Gautron, Biddulph, Kubisch, Schmid, Stich; 2026,
  DOI 10.1145/3820021): partitioned TLAS + automatic clustered LOD + opacity micromaps for tens of millions of plants
  (The Witcher 4's forests).

## What the extension gives

- **CLAS**: a cluster of at most 256 triangles and 256 vertices (device limits `maxTrianglesPerCluster`,
  `maxVerticesPerCluster`). A CLAS can't be traced alone.
- **Cluster template**: the position-independent work for a cluster, built once from its indices. Instantiating it
  with a new vertex buffer makes a CLAS far faster than building one.
- **Cluster BLAS**: a BLAS made of CLAS references. It goes into an ordinary TLAS instance by its device address.
- One indirect command (`vkCmdBuildClusterAccelerationStructureIndirectNV`) runs many operations from arrays in GPU
  memory. Destinations are implicit (packed by the driver), explicit (addresses we give), or the command only
  computes sizes. In explicit mode the size query returns the worst case for one structure.
- No refit. Animated geometry is rebuilt every frame, which is the point: cost scales with clusters, not with a
  triangle BVH.
- Hit shaders see `gl_PrimitiveID` counted inside the cluster, and `gl_ClusterIDNV`, a value we pick per cluster
  (`gl_ClusterIDNoneNV`, -1, for ordinary BLAS hits).
- The ray tracing pipeline must opt in (`VkRayTracingPipelineClusterAccelerationStructureCreateInfoNV`). Ray queries
  need only the device feature.

## The fork's design

Behind `rendering/pathtracing/cluster_acceleration_structures` (on by default, read every frame, so a bench can A/B it in one run; the extension itself is enabled wherever the device has it). Devices without the
extension, and lavapipe, keep today's path unchanged.

1. **Templates per mesh surface.** The first time an animated surface is seen, its LOD 0 index buffer is read back
   asynchronously (no stall; the surface stays on the classic BLAS until its templates are built). Triangles are cut,
   in mesh order, into clusters of up to 128 triangles and 256 unique vertices (clamped to the device's limits). Each
   cluster's ID is its first triangle index. A copy of the indices (16- or 32-bit, global into the vertex buffer, as
   the sample's non-dedicated mode) is uploaded and one template per cluster is built once from it, with explicit
   destinations; the copy is freed after the build. Templates stay while used and 600 frames after.
2. **Per animated copy, every frame.** A captured or skinned instance (its own copy of the positions) or a captured
   merged MultiMesh (N copies of the surface in one vertex buffer) instantiates its surface's templates on its vertex
   buffer: copy r uses the buffer at r·V vertices, with cluster ID offset r·triangles. Then one cluster BLAS is built
   from those CLAS, at an explicit address the entry keeps, so its TLAS records never change.
3. **Batching.** All instantiations of the frame go in one command per 1 GB block (implicit destinations: the driver
   packs the CLAS and writes their addresses into one array, which the BLAS records point into), then all cluster
   BLASes in one more command. The records are uploaded only when the set of copies used this frame changes. Only
   copies used this frame are built, so an entry kept for reuse costs nothing until it is traced again. Full memory
   barriers sit on each side, like the opacity micromap build. A second viewport in the same frame rebuilds only if
   it used a copy the first did not.
4. **TLAS.** A cluster BLAS is registered with RenderingDevice as a BLAS view of its address
   (`blas_create_from_cluster()`), so TLAS records, keyed records and validation are untouched.
5. **Shaders.** With `RT_CLUSTERS`, a hit's triangle is `gl_PrimitiveID + max(gl_ClusterIDNV, 0)`, in hit shaders, ray
   queries and the fog's shadow queries. Because cluster IDs are first-triangle indices in mesh (or replicated)
   order, `RT_GeometryData` and every attribute fetch stay as they are.
6. **Scheduler.** A capture whose surface has templates is updated every frame (`RTSchedulerItem::every_frame`),
   outside the build and refit budgets, since its BLAS is rebuilt every frame anyway. The capture (the `vertex()`
   rerun) and the merge still happen each frame for those surfaces; they are counted as updated in
   `RT_DYNAMIC_UPDATED`.
7. **Fallback.** Swept-sphere hair, 2D and non-indexed surfaces, devices without the extension and a failed cluster
   build (which turns the path off for the session) all keep the classic BLAS.

Code: `render_raytracing_clusters.cpp` (module), `RenderingDevice::cluster_build()` and
`blas_create_from_cluster()`, `RenderingDeviceDriverVulkan::command_build_clusters()`; tests in
`tests/servers/rendering/test_render_raytracing_clusters.cpp`.

Positions are lossless (`positionTruncateBitCount` 0) and triangles are the mesh's own, so the traced geometry is the
same as the classic BLAS. The only change is that every plant moves every frame.

## Next

- **Partitioned TLAS** (`VK_NV_partitioned_acceleration_structure`): partitions by world cell, plants and cages in
  the global partition while they move. It replaces the TLAS build at the RenderingDevice level, so it needs its own
  step and a PC measurement first.
- **Opacity micromaps on clusters**: templates can carry OMMs (`opacityMicromapArray`), which would bring the static
  path's OMM win to swaying leaves.
- **Cluster LOD** (`vk_lod_clusters`): far plants traced at a coarser cluster level. This replaces the optimisation
  thread's per-surface mesh LOD for captured surfaces once both exist.
- **Raster**: the same clusters drawn with mesh shaders and cluster culling/LOD cut raster triangle cost too (Paulo
  asked, 4 Dec). Raster already moves plants every frame, so it never had the jumps.
