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

## Mega Geometry 2.0 streaming: what is left, and in what order (13 Dec)

Read again against the newest releases: RTXMG 2.2.1 (6 Nov 2026, `docs/ClusterLOD.md`) and nvpro `vk_lod_clusters`
(4 Dec 2026: `docs/streaming.md`, `blas_sharing.md`, `blas_caching.md`, `blas_merging.md`, `clas_allocation.md`,
`hitbased_streaming.md`). No newer public source found. What they add over steps 1 to 4 here:

- **Streaming by group.** Geometry and CLAS pools (2 GB each), GPU requests read back a frame later, up to 256 group
  loads a frame through an upload ring, the coarsest groups always resident, groups aged out when no traversal or hit
  touched them (hit-based streaming keeps groups that only secondary rays reach).
- **BLAS sharing, caching, merging.** Instances are classified to a conservative LoD range from two spheres per level
  (rotation invariant), without a full traversal. Instances whose range starts at a cached discrete level use that
  level's BLAS, built once per geometry; one detailed instance can lend its BLAS to coarser ones; near instances can
  share one merged BLAS at the finest detail any of them needs. Caching needs the persistent CLAS allocator (fixed
  CLAS addresses while resident).

What applies to this engine:

- Meshes are resident in RAM and VRAM as whole meshes, and the PT memory that grew without bound was the captured
  animated plants, which the capture budget (ece662937c) now caps and the per-copy cut already thins. Group streaming
  from RAM to VRAM pays only once a scene's static mesh data itself presses on VRAM; no measured scene does yet
  (meadow 12.6 GB RD with proxies off, 9 Dec). So streaming is not the next step.
- The part with a measurable target is far static geometry traced at full detail (rocks, trunks, cliffs: shared mesh
  BLASes, 147 k triangles a scanned rock at 250 m). Caching is the RTXMG piece that fits it: one BLAS per geometry per
  coarse DAG level, chosen per instance by the conservative range test, no per-frame builds, memory a few levels per
  mesh. The engine already traces discrete Godot LODs for MultiMesh records (`mesh_lod`, `mesh_lod_per_record`,
  stack f0303976d0, off by default), which is the same mechanism with coarser error control.

Order:

1. 4090 data first (next-batch-mega-geometry.md "13 Dec"): meadow `cluster_lod` and `mesh_lod` per-frame A/Bs in one
   launch, the cluster_lod rocks pair, and an open world `mesh_lod` launch. If far LOD in the trace pays nothing on
   the 4090, stop here and record it (lesson 9: no savings quoted before the owner's data).
2. If it pays: cached DAG-level BLASes for static instances (`blas_caching.md`): per mesh with a hierarchy, BLASes
   for the coarsest N levels (default 4, cluster BLAS from that level's clusters, or a plain BLAS over that level's
   index range where cluster AS is off); per instance and frame the conservative minimum level from its sphere at
   the nearest point and the level's maximum error (the `blas_sharing.md` test, 1 px); the instance's TLAS record
   points at the cached BLAS of that level, else at the full mesh BLAS. Replaces `mesh_lod`'s Godot LOD pick for
   meshes that have a hierarchy; parity gate 45 dB crops against full detail.
3. GPU classification (one thread per instance, writes the record's BLAS address) once step 2's CPU pick shows in
   RT_TLAS_CPU at open-world counts; the GPU TLAS records pass already writes records on the GPU.
4. Group streaming with pools, readback requests and hit-based ageing, only when a scene's static mesh data needs it.

## Status

Steps 1 to 4 are built (render_raytracing_clusters.cpp `_dag_template`, `_partition_dag`, `_cut`,
`_adapt_lod_budget`; settings `cluster_lod`, `cluster_lod_pixel_error`, `cluster_lod_budget_mb` 2048). Details:

- The hierarchy's full-detail clusters come first in its index buffer (clodBuild hands out the first level's groups
  before any simplified one; checked when the templates are made). The entry's `primitive_count` is their triangle
  count, so emissive light sampling picks full-detail triangles only.
- Copies with an opacity micromap keep the plain templates (the micromap indexes the mesh's own triangle order), as
  do merged MultiMesh copies (one cut per merge is step 5).
- The cut changes only the instantiate records: the cluster BLAS is sized for the whole hierarchy once, so a new cut
  never reallocates. The records are uploaded only when a cut changes.
- Lavapipe has no cluster extension: the bench (docs/bench/cluster_lod) differs on and off only by its run-to-run
  noise (1415 px vs 1161 px between two runs of one setting). The 4090 numbers are in next-batch-mega-geometry.md.

Parity: at 1 px error the cut changes no more than the raster's own LOD does. The PC A/B compares the PT bamboo shot
with `cluster_lod` on and off at 100% crop (perf_gate: no 256 px crop under 45 dB).
