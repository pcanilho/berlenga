# Cluster LOD for the path tracer (Mega Geometry 2.0 style)

Goal: trace far geometry at the detail the screen can show, from one cluster LOD hierarchy per mesh, with cluster
acceleration structure (CLAS) memory held to a budget. Built on the GPU-driven plants work's hierarchy (PR 441,
`mesh_surface_get_clusters`, meshoptimizer clusterlod), so raster and path tracing pick from the same clusters.

## Sources (newest first)

- NVIDIA RTX Mega Geometry 2.0 (RTX Kit 2026.3; RTXMG v2.0.0, 28 Aug 2026; first game Gears of War: E-Day, Oct
  2026). `docs/ClusterLOD.md` in NVIDIA-RTX/RTXMG: a D3D12 / Vulkan port of nvpro `vk_lod_clusters`. Clusters of
  128 triangles and 128 vertices, groups of 32, each group simplified to half, until one cluster is left. Each group
  stores an error and a sphere. A node tree over the groups (width 8) is walked on the GPU per instance per frame, and
  the walk stops where the projected error drops under `2 tan(fov / 2) * lodPixelError / viewportHeight`
  (default 1 px). Frustum and HiZ culling "soften" the cut (coarser off screen and when hidden) instead of dropping
  geometry. Streaming works per group, through GPU requests serviced a frame later, up to 256 loads a frame. The
  geometry pool and the CLAS pool are 2 GB each. Adaptive error: above 85% pool occupancy the pixel error rises 2% a
  frame, and it recovers below 70%. One BLAS per instance per frame from its cut. Far instances on the same coarse
  levels share one BLAS, the coarse levels are cached, and near instances of a geometry are merged.
- Alan Wake 2 used the 0.9 beta (2025 patch): about 1 GB less VRAM and +13% on a 4090 at 4K (NVIDIA figures).
- Kapoulkine, meshoptimizer `clusterlod.h` (2025-2026), the builder PR 441 uses. Draw a cluster when its own group's
  simplified error is over the threshold and its refined group's is at or under it. Errors are monotonic, so the cut
  is crack-free.
- Karis et al., "Nanite", SIGGRAPH 2021 Advances: the DAG and the parent / child error test.

## What applies here

- The engine keeps whole meshes resident, so there is no disk streaming to do. What grows without bound is the
  per-frame CLAS and BLAS memory of animated geometry: the bamboo shot captured 488 M triangles a frame
  (issue #430: 62 GB on a 24 GB card). RTClusters already rebuilds every animated surface's CLAS each frame from
  templates. A cut per instance makes it build only the clusters the view needs. So "streaming" here means the
  budget: the CLAS pool caps what is built, and the error adapts as RTXMG's does.
- Static (non-animated) meshes keep their shared mesh BLAS for now. A per-instance cut there needs RTXMG's sharing
  and caching to avoid one BLAS per instance; that is step 4.

## Steps

1. **Hierarchy on the CPU.** Mesh storage keeps the hierarchy's table, with first index, count, own group sphere and
   error, and refined group sphere and error per cluster, next to the GPU copy. Clusters of one group are contiguous,
   so groups are recovered from runs of the same own-group bounds.
2. **Templates from the hierarchy.** An animated surface with a hierarchy gets one cluster template per hierarchy
   cluster (all levels), from its cluster-ordered index buffer. A cluster's ID is its first triangle there, so hit
   shading reads that index buffer for the surface (the entry's index copy is the hierarchy's while it traces
   clusters).
3. **The cut, per instance per frame (CPU first).** Use the view's camera and projection: projected error =
   `error * scale / max(distance - radius * scale, z_near) * proj`, with `proj = viewport_height / (2 tan(fov / 2))`.
   A group whose own error projects under the threshold is skipped whole. Only the chosen clusters are instantiated,
   and the BLAS is built from them. There is no frustum cut: off-screen geometry still shades reflections and
   shadows. Setting `rendering/pathtracing/cluster_lod` (on) and `cluster_lod_pixel_error` (1.0).
4. **Budget.** `rendering/pathtracing/cluster_lod_budget_mb` caps the CLAS bytes. Above 85% the pixel error rises 2%
   a frame, and it falls back below 70% (RTXMG's numbers).
5. **Later:** a GPU walk over clodBuildHierarchy nodes when the CPU cut costs too much; shared and cached coarse
   BLASes for static instances (RTXMG's sharing and caching); a softer cut off screen and when occluded (RTXMG
   "Soft" culling, which needs a view-independent check for secondary rays).

Parity: at 1 px error the cut changes no more than the raster's own LOD does. The PC A/B compares the PT bamboo shot
with `cluster_lod` on and off at 100% crop (perf_gate: no 256 px crop under 45 dB).
