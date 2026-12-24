# GPU-written TLAS records (RTXPT 1.9 style)

## Ask

Paulo (8 Dec 2026, from the optimisation survey): write the TLAS instances on the GPU, following RTXPT 1.9, for the
CPU-bound valley and S1 frames. Profile the CPU TLAS fill first.

## Latest sources

- NVIDIA RTXPT v1.9.0 (24 Oct 2026): "TLAS instance descriptors are now generated on the GPU each frame", optional
  frustum and distance culling (off by default), "sparse GPU updates", parallel TLAS and instance processing.
  `Rtxpt/Shaders/TLASCull.hlsl`: one thread per mesh instance reads the GPU instance transform and a static table
  (BLAS address, OMM BLAS address, mesh index) that `Sample::UploadTLASInstanceData` rebuilds only when the BLAS
  pool's generation moves; culled instances keep their slot with mask 0 (`AllowEmptyInstances`); culling is off
  while accumulating references because rays are not bounded by the view.
- The fork already had the sparse half: persistent instance slots (`rendering/pathtracing/persistent_instances`,
  8 Nov) keep each static instance's records and rows and send only changed keys to the GPU (keyed TLAS builds), and
  tetrahedral cages already write their TLAS records on the GPU (`tet_cage_transforms.glsl`, cage block appended to
  the TLAS build, cage record table for the MultiMesh record of a shared entry).

## Profile (BERLENGA_TLAS_CPU_STATS=N, cloud lavapipe, docs/bench/open_world 100k nodes = 140k instances)

| slots | TLAS fill | render thread CPU | where |
|---|---|---|---|
| off (the default until now) | 54 ms | 85 ms | gather 41, AS build input 9, rows 4 |
| on | 4.3 ms still, 4.9 ms with 500 movers | 33-41 ms | the walk over the visible list |
| on, as 64 m MultiMesh tiles | 6.2 ms | 20 ms | gather 4.6, multimesh 1.0 |

So the valley and S1 path-traced frames, which ran with slots off, spend most of their render-thread CPU writing the
TLAS. Slots on removes 90% of it (the 4090 showed 25 -> 2.3 ms on 8 Nov). What slots can't keep is everything
written per frame: instanced MultiMesh copies whose MultiMesh or LOD changed, moving copies, captured surfaces.

## Built (stack claude/cluster-lod-streaming-1796696163)

`rendering/pathtracing/gpu_tlas_records` (off until the PC A/B, read every frame). An instanced MultiMesh surface
(over `multimesh_merged_blas_max_triangles`) whose copies don't move this frame becomes one job: the CPU pushes one
geometry entry per level and mirroring, shared by every copy (`RT_GEOM_FLAG_CAGE_RECORD`, so hits find their
MultiMesh record in the cage record table), and `multimesh_tlas_records.glsl` writes each copy's record into the
cage block straight from the MultiMesh buffer: node times record transform, the copy's level by Godot's screen-space
test (as `mesh_lod_per_record` picks it on the CPU), off-screen cull with mask 0 (RTXPT's convention), mirrored copies
on the mirrored entries. The CPU no longer touches the copies, so a moving camera costs nothing per copy and the
MultiMesh keeps no slot. Moving copies (motion entries), transparent surfaces (transparent TLAS), billboards, cages
and emissive StandardMaterial3D surfaces (NEE candidates) stay on the CPU path. Partitioned TLASes get 26-word write
records like the cages.

Fixed on the way: GPU-written cage records lacked the persistent row offset, so with slots on their custom indices
pointed at the wrong rows; both passes now add it.

## Lavapipe (docs/bench/record_lod --gpu-records=1)

- Still camera: 4 px differ (61.2 dB) vs the CPU path; slots off: 5 px.
- Camera moving 30 m: 13 px (63.2 dB) vs the CPU path.
- CPU TLAS fill while moving 0.20 -> 0.15 ms on this 320-copy scene; GPU timings on lavapipe are not meaningful.

## 9 Dec: device loss on the 4090 (integration 1a71b98d), fixed

Meadow PT lost the device three frames after `gpu_tlas_records` was turned on (READ_INVALID in the trace plus two
instruction pointer faults). The integration tree carries PR 454 (bounce hit groups: two SBT records per hit group
slot, `RT_SBT_RAY_TYPES`), which multiplies the slot in `_rt_rd_instance()` and the cage job. The GPU record job
built its hit group word by hand from the bare slot, so every custom hit group copy (the plants) pointed at the wrong
SBT record. The job now encodes through `_rt_rd_instance()` like every CPU record, so the slot-to-record mapping lives
in one place. The persistent slots' global key also hashes the switch, so a runtime flip resets every slot.
Lavapipe (no PR 454, no partitioned TLAS): GPU vs CPU records 0 px moving; `record_lod --flip=8,12` (slots off, then
GPU records on, the PC shot order) 0 px vs a launch with GPU records from the start.

## 24 Dec: moving copies

Falling leaves (12,000 copies whose records change each frame) were the meadow's last copies written by the CPU: a row,
an entry and a motion transform each. They now share the job's rows as still copies do. The rows' motion index points at
the node's previous transform; the entry after it holds the address and stride of last frame's records, and the hit
multiplies the two for its own copy (`rt_prev_world_pos()`), read only where a motion vector is written. The previous
records are in the MultiMesh's buffer already, for the rasterizer's motion vectors. Not while a persistent slot is
being stored: a slot keeps its rows.

Lavapipe, `docs/bench/persistent_mm --scene=moving --fall --groups=16`, `--gpu-records=on` against `off`: picture and
velocity texture equal to the bit. Meadow: 12,522 -> 553 instances a frame written by the CPU, rows sent 25,000 -> 14,000.

## PC

Meadow and valley PT with `multimesh_merged_blas_max_triangles=256`: `gpu_tlas_records` on vs off with
BERLENGA_TLAS_CPU_STATS=60, realtime CPU and GPU ms, perf_gate still.
