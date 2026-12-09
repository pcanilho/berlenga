# Per-record mesh LOD for instanced MultiMesh copies in the path tracer

## Problem

A MultiMesh over `rendering/pathtracing/multimesh_merged_blas_max_triangles` is traced as one TLAS instance per
record over the mesh's shared BLAS (`_add_expanded_mm_surface`). With `rendering/pathtracing/mesh_lod` on, static
meshes and merged MultiMeshes trace the level the rasterizer draws, but expanded records always traced full detail:
`bake.lod` was picked for the whole MultiMesh and then ignored on the expanded path. Lowering the merge cap to 256
(instanced rest copies, the meadow VRAM cut, -4.9 GB on the 4090) moves most plant and rock MultiMeshes onto this
path, so far copies of a 100 m field all traced their finest level.

## What others do (latest first)

- NVIDIA RTXPT 1.9 (Oct 2026): TLAS instances written on the GPU each frame, optional distance cull; BLAS per mesh,
  no per-instance LOD (it traces one level per mesh).
- NVIDIA vk_lod_clusters (2025-2026): "BLAS sharing": instances of the same geometry pick a shared BLAS built at the
  lowest detail they need, by distance; cluster LOD per instance otherwise.
- UE 5.7 ray tracing guide: instanced static meshes trace one LOD per component unless
  `r.RayTracing.Geometry.InstancedStaticMeshes` evaluates WPO per instance; distance/angle culling
  (`r.RayTracing.Culling`), Ray Tracing Group Ids, proxies (2 LODs) for Nanite.
- NVIDIA HPG 2026 massive dynamic foliage: per-instance LOD selection for traced foliage, static beyond a cutoff.

The per-instance shared-level form (vk_lod_clusters' BLAS sharing) fits the fork: `process_surface_lod` already
builds and caches each level once per surface for static meshes.

## Built (stack claude/cluster-lod-streaming-1796696163)

- `rendering/pathtracing/mesh_lod_per_record` (default on, read every frame; acts only while `mesh_lod` is on).
- Each expanded record picks its level with Godot's own test (`mesh_surface_get_lod`): the record's bounding sphere
  distance from the camera, its largest axis scale times the instance's `lod_bias`, against
  `screen_mesh_lod_threshold` and the LOD distance multiplier. Levels are shared through `process_surface_lod`
  (one BLAS per surface and level). Opacity micromaps stay on level 0 only, as for static meshes. Cages, billboards
  and ray proxy surfaces keep full detail.
- Persistent slots: a record's distance moves no faster than the camera, so the slot stays valid while the camera
  is within `min |distance - switch distance|` over its records of where it was written
  (`RTPersistentInstances::lod_keep`, checked in `can_keep`). Still cameras keep every slot; a moving camera
  rewrites the slots whose records cross a switch. Threshold, multiplier and projection are in the global key.
  LOD BLASes referenced by kept slots are not evicted.
- `BERLENGA_PERSISTENT_STATS=N` prints kept/written instances averaged over N frames (1 = every frame; a line a frame can cost milliseconds on a Windows redirect and only while slots are on, so timed A/Bs use N >= 60).

## Lavapipe (docs/bench/record_lod, 320x180, 40 rows x 8 rocks, 4.1k tris each, --fixed-fps 30)

- TLAS primitives 1,351,682 -> 53,182 (same 321 instances); still 30.1 dB per pixel, 41.4 dB 4x4-averaged vs full
  detail (launch-to-launch noise 92.7 dB). The difference is per-pixel sparkle on rock surfaces, the same level the
  rasterizer draws at that resolution; at 1440p the 1 px threshold keeps finer levels.
- Moving camera (30 m), persistent slots on vs off: 9 px differ, 77.5 dB; without record LOD the same pair differs
  by 7 px (existing persistent-path rounding). Slots kept 321/321 once the camera stops, 320 written per frame while
  it moves.

## PC A/B

On the meadow and valley with `multimesh_merged_blas_max_triangles=256` and `mesh_lod` on: `mesh_lod_per_record`
on vs off, trace time and a perf_gate still at 2560x1440. The default for `mesh_lod` itself stays off until then.
