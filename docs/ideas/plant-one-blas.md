# One BLAS a plant (23 Dec)

Setting: `rendering/pathtracing/merge_plant_parts` (on). Continues [plant-assemblies.md](plant-assemblies.md); the same fault as
[grass-patches.md](grass-patches.md), one level up.

## Problem
A plant drawn as mesh parts (`RenderingServer.mesh_set_parts`) enters the TLAS once a part. A moso bamboo has about 30: 24 twig
kinds and more, each a merged BLAS of every twig of its kind, so each one's box is the whole crown. On the 4090 (A13, 23 Dec) the
meadow's 661 plants were 19,818 of its 32,558 instances besides grass. A ray entering a crown walks into all 30, and again in the
next culm's. In the same view the trace is 28 of 40 ms (A30), with shader units issuing 3 to 6 % of the time (Nsight, A22): threads
wait on traversal.

## What others do
- NVIDIA, Best Practices for Using RTX (updated): "Consider merging BLASes when instance world-space AABBs overlap
  significantly"; "Tracing performance against a BLAS doesn't depend on the number of geometries in it"; "Geometries merged into a
  single BLAS can still have unique materials".
  https://developer.nvidia.com/blog/best-practices-for-using-nvidia-rtx-ray-tracing-updated/
- Epic, Ray Tracing Performance Guide: "When meshes overlap, the ray must traverse them all independently to find the closest
  hit".
  https://dev.epicgames.com/documentation/en-us/unreal-engine/ray-tracing-performance-guide-in-unreal-engine
- NVIDIA's forest demo (van Antwerpen et al., HPG 2026, 10.1145/3820021) makes one BLAS of each far cell's plants.
- Epic's Nanite Foliage page (assemblies of up to 65k part instances) says nothing on how they are ray traced.

## Design
- **Which parts**: of one plant (the MultiMesh's instance and record), with the same hit group, ray mask, instance flags and
  transform. The hit group table has a stride of 0 within a BLAS, so its geometries share one; a bamboo's leaves and wood end up in
  one BLAS per material hit group. The far planes and cards stand for a whole plant and stay as they are; so do parts that emit
  light (their light names their row) and transparent ones.
- **The BLAS** holds one geometry a part, over the part's merged vertices, indices and micromap. Nothing is baked again.
- **Hits need no shader change**: they find their row at custom index + geometry index. A plant's rows are copied one after another,
  and its parts' own entries get mask 0, which RenderingDevice leaves out of the build.
- **Resting plants** with the same parts at the same levels share a BLAS, built once for tracing speed and compacted. Its key is the
  parts' merged entries and their bakes: a part baked again makes another one. New ones are held to 2M triangles a frame; until then a
  plant is traced by part.
- **Swaying plants**: the captured plants of a MultiMesh have one capture a part, each over all of them. These get one BLAS too,
  refitted instead of the parts' own, so no triangle is updated twice. It is rebuilt once the parts the scheduler wanted rebuilt
  add up to a third of it. A part that goes back to its own BLAS has it built from its last capture first (`blas_behind`).
- **Kept slots** (persistent_instances): the plant's entry and rows follow the slots'. Its parts keep theirs; a row written again is
  copied on upload (`mirror_rows()`), and a part whose slot is written, freed or loses its BLAS undoes the plant, which is made again
  the same frame from what is there. A still view does no work.

## Cost
The parts keep their own BLASes, for the frames a plant can't be one: up to their memory again. All 3,285 merged BLASes of the
meadow, other kinds included, took 491 MB (A13), so under that. The duplicated rows are 176 bytes a part.

## Checked
Lavapipe, `docs/bench/persistent_mm --scene=parts` (plants of five parts, half of them swaying), with the setting off against on, 0
pixels of the stills differ: with and without slots, mesh_lod on and off, a walking camera, switched every 3 frames in the run, every BLAS moved
(RD_BLAS_COMPACTION_MOVE_ALL). 144 part entries became 60. `tools/precheck.sh` runs it. Lavapipe says nothing about speed.

## Open
- The gain on the 4090: job next-batch-traced-plants.md.
- Dropping the parts' own BLASes while their plant holds, if the memory matters.
- Neighbouring culms still overlap each other: one BLAS a clump is the next step if the trace shows it.
