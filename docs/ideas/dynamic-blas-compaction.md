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

## Cloud proof (lavapipe)

- docs/bench/dynamic_blas (80 swaying stems, captured): the frame with the switch off, on, and on with every copy
  forced (RD_BLAS_COMPACTION_MOVE_ALL=1, 162 moves including the 80 dynamic BLASes, refitted each frame afterwards)
  is byte-identical. No rebuild after compaction (no further size queries). rt_memory --medium identical off/on.
- Sync validation: no hazards. The installed validation layer (1.3.275) crashes in its core checks on a refit whose
  source was a compaction copy's destination (it has no build info recorded for copy destinations); with core
  checks off and sync on the run is clean, and without forced copies the core checks are clean too. Lavapipe
  reports compacted size equal to build size, so the saving itself can only be measured on the 4090.
