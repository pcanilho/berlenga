# Dynamic BLAS compaction

Goal: cut the path tracer's acceleration structure memory for deformed geometry (vegetation in wind above all), with
the same traced frames. Switch: `rendering/rendering_device/acceleration_structure/dynamic_compaction` (on), env
`RD_BLAS_DYNAMIC_COMPACTION=0/1`.

## Sources (newest first)

- NVIDIA, "Path Tracing Optimizations in Indiana Jones: Opacity MicroMaps and Compaction of Dynamic BLASs" (2025).
  The vegetation BLASes (waving in wind, bent under the player) are built with PREFER_FAST_BUILD | ALLOW_UPDATE |
  ALLOW_COMPACTION, compacted, then refitted for the rest of their life. They are never rebuilt: a rebuild needs the
  full size again, and plants return to their rest pose so refit quality holds. Peru scene: all BLASes 1027 MB to
  606 MB (41%); compacted BLASes were mostly 40 to 60% of their build size, the smallest about 30%. This was what let
  full path tracing fit 12 GB GPUs.
- Vulkan spec, vkCmdBuildAccelerationStructuresKHR: an update's destination needs at least the build size "or the
  result of querying the corresponding VK_QUERY_TYPE_ACCELERATION_STRUCTURE_COMPACTED_SIZE_KHR" when updating a
  compacted structure: refits in compacted storage are legal and never need more than the compacted size.
- NVIDIA, "Best Practices for Using NVIDIA RTX Ray Tracing (Updated)" (2022, revised July 2023): refits suit limited
  deformation; large deformation since the last rebuild makes tracing slow; "detecting when a rebuild is needed is
  hard", so a periodic rebuild is a reasonable default. Degenerate (collapsed) primitives in a refitted BLAS make it
  non-optimal. No numeric threshold.
- Unreal Engine 5.6/5.7 (Epic, forum answer and UE-358780, Dec 2025 to May 2026): dynamic geometry is refitted and
  rebuilt by force after `r.RayTracing.DynamicGeometry.ForceBuild.MinUpdatesSinceLastBuild` updates, at most
  `...ForceBuild.MaxPrimitivesPerFrame` primitives a frame: an update count, not a bounds test.
- Background, no newer source with a number: refits keep the tree and only loosen its boxes, so the traversal cost
  grows with the bounds' surface area (the SAH); RT-DEFORM (Lauterbach et al. 2006) and asynchronous BVH rebuilds
  (Ize et al. 2007) rebuild when that cost has grown. No published threshold exists; 1.5x is the starting value and
  the PC A/B (trace time with the switch off and on) sets it.

## What the fork does

- RD (rendering_device.cpp): ALLOW_UPDATE BLASes get ALLOW_COMPACTION too and join the static compaction pipeline
  (size query after the build, read back when the frame is done, copy into storage of that size, old storage freed
  once every TLAS has moved). A refit no longer cancels the pending copy (topology_serial: only full builds count);
  refits then run in the compacted storage. A rebuild takes full storage back first, as for static BLASes. A tracked
  blas_update() on a BLAS compacted in the same frame becomes a build (nothing orders it after the untracked copy).
- Path tracer scheduler: with dynamic compaction on, items under rt_blas_update Auto are refitted instead of rebuilt
  every `dynamic_rebuild_interval_frames` updates, and rebuilt once their bounds' surface area exceeds
  `rendering/pathtracing/dynamic_refit_area_ratio` (1.5) times the area at their last rebuild (spreading particles,
  large deformations). Shader `rt_blas_rebuild` and per-instance Rebuild Only are unchanged.

## Measured bounds (13 Dec)

The area test above reads the instance's AABB. Two cases it can't see. The second is the likely cause of the PT hang
on a talking head with bound facial hair (brows alone, 131k triangles, hangs too); the 4090 check with compaction off
(pc-jobs next-batch-hair-binding.md 0b) is still to run:

- A fixed custom AABB (PhysXHair3D, any node with `custom_aabb`): the geometry inside can grow or collapse and the
  AABB never changes, so the item is refitted forever.
- A first build on points that were all in one place: the hair's positions texture starts as zeros until the
  solver's first step, and a capture recorded before it collapses every strand. The BLAS keeps that build's tree;
  once the real points are in, every refitted node spans the whole groom, and every ray tests nearly every triangle
  (the 4090 logs show 10 s+ frames still advancing before the device loss). With compaction off a rebuild every 4
  updates replaces the tree within frames, and lavapipe rebuilds on update anyway, so the cloud never showed it.

So the scheduler also compares the bounds of the captured points themselves: `capture_bounds.glsl` reduces each
recorded capture of an Auto item (min/max per workgroup of 4096 points, ordered-integer atomics per capture, about
12 bytes a point read once, right after the capture wrote them), the result is read back a few frames later, and an
item is rebuilt when its latest measured area exceeds the ratio times the area measured on the points of its last
rebuild (a collapsed build measures 0, so any real extent counts). Measurements of an older build are dropped (a
serial per rebuild). The AABB test stays: it needs no read-back. A rebuild for grown bounds now takes the frame's
first build past the triangle budget, as REBUILD items do: a groom of a few million triangles is larger than the
whole 500k budget, so before this its bounds rebuild could never run.

`BERLENGA_PT_REFIT_LOG=1` prints the bounds each rebuild was measured on (`PT_REFIT slot N built on bounds of ...`;
2: every measured refit too) and a line for each frame with rebuilds the measured bounds asked for.
`BERLENGA_PT_MEASURED_BOUNDS=0` turns the measurement off (the AABB test alone, as before) for A/B runs.

Swaying plants are measured too: a stem built upright and refitted while bent is rebuilt once its bent bounds pass
the ratio, then refits again (a rebuild resets the reference, and shrinking never rebuilds), so each plant settles
after a few rebuilds near its widest sway. The 4090 A/B counts these on the meadow and times the trace. Not covered, as no published test exists for
it: a tangle under fixed root bounds (strands crossing over in wind). The 4090 did show it, on simulated hair (225 ms of
GPU time a frame refitted, 41 ms rebuilt), so long strands are rebuild-only now: hair.md, "Rebuilt BLAS". The other
refitted surfaces of the same scene (skinned bodies, cloth, stubble, brows and lashes) showed no such rise.

## Build flags (23 Dec)

Captured geometry was built with PREFER_FAST_BUILD, from when it was rebuilt every fourth update. Since dynamic
compaction it is built once and then only refitted, and a refit keeps the tree, so every ray pays for that one build.
`rendering/pathtracing/dynamic_blas_fast_trace` (off since 24 Dec: no difference in the traced meadow on a 4090) builds it with PREFER_FAST_TRACE | ALLOW_UPDATE instead. Particles,
camera-facing MultiMeshes, dice meshes and `rt_blas_rebuild` stay on fast builds, and so does everything when dynamic
compaction is off.

Sources disagree, so the 4090 decides:
- Indiana Jones (above, 2025) ships PREFER_FAST_BUILD for the same refitted vegetation and does not say why.
- NVIDIA, "Best Practices for Using NVIDIA RTX Ray Tracing (Updated)" (2023): fast trace for what is built once; for
  dynamic BLASes the best flag depends on the build and trace cost, "test".

What it can cost: longer builds when plants first appear and when bounds grow past the ratio (the build triangle budget
is unchanged), and another compacted size.

Checked on lavapipe: docs/bench/dynamic_blas and docs/bench/persistent_mm (mixed, parts) give the same stills with the
setting on and off, every BLAS moved by compaction. Neither the speed nor the memory can be judged there.

## Cloud proof (lavapipe)

- docs/bench/dynamic_blas (80 swaying stems, captured): the frame with the switch off, on, and on with every copy
  forced (RD_BLAS_COMPACTION_MOVE_ALL=1, 162 moves including the 80 dynamic BLASes, refitted each frame afterwards)
  is byte-identical. No rebuild after compaction (no further size queries). rt_memory --medium identical off/on.
- Sync validation: no hazards. The installed validation layer (1.3.275) crashes in its core checks on a refit whose
  source was a compaction copy's destination (it has no build info recorded for copy destinations); with core
  checks off and sync on the run is clean, and without forced copies the core checks are clean too. Lavapipe
  reports compacted size equal to build size, so the saving itself can only be measured on the 4090.
