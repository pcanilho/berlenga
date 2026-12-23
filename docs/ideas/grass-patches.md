# Grass patches: one BLAS a rested tile (23 Dec)

Setting: `rendering/pathtracing/grass_patches` (on). Continues [grass-rest-variants.md](grass-rest-variants.md).

## Problem
A rested blade was a TLAS instance of its variant's BLAS. On the 4090 (build A22) the meadow's TLAS held 1,169,023
instances a frame, 1,127,583 of them single blades of 354 tiles. A blade is 1 to 7 triangles, so:
- `mesh_lod` could not help: rested tiles never reach the level pick, and a blade has no triangles to spare.
- Every blade costs a TLAS leaf and an instance transition, and a field's blades overlap: a ray through the sward enters
  the box of every blade it passes.
- Each frame wrote 1.1M GPU records and rebuilt the TLAS over them (~3.8 ms), with 279 MB of TLAS, 183 MB of staging and
  92 MB of keyed records.

## What others do
- NVIDIA, Best Practices for Using RTX (updated): merge BLASes whose instances' world bounds overlap much; the cost of
  tracing a BLAS doesn't depend on how many geometries it holds.
  https://developer.nvidia.com/blog/best-practices-for-using-nvidia-rtx-ray-tracing-updated/
- NVIDIA's forest demo (van Antwerpen et al., HPG 2026, 10.1145/3820021) makes one BLAS of each far cell's plants. It leaves
  grass blades as future work.
- Our own far plane aggregates (mesh_lod_plane_aggregates) do it for far trees' cards.

## Design
- **Bake** (rest_patch_bake.glsl): once a tile's live count is back, a compute pass writes every live blade's vertices in
  the node's space (record x RT_REST_TRANSFORM x the variant's captured position) and one fast-trace BLAS is built over
  them, compacted after. The indices are the blade mesh's, replicated once for 65,536 copies and shared by every tile
  of that mesh.
- **Trace**: one TLAS instance and one geometry entry (`RT_GEOM_FLAG_REST_PATCH`) a tile.
- **Hit** (raytracing_rest_patch_inc.glsl): the triangle gives the blade (live list) and the triangle in its variant. The
  hit's entry, primitive and object to world are replaced with the ones the blade's own instance would have given, before
  anything reads them, so shading is the same code on the same numbers. Compiled only into materials with rest variants;
  every other hit group now leaves out the rested-copy code it used to carry.
- **Ray queries** (shadow candidates, the reflection's motion) read the patch's own positions, indices and the source's
  UVs, which its entry describes.
- **Change**: the record pass runs again whenever a map or uniform vertex() reads changes, most often without moving a
  blade. rest_records_compact.glsl now returns a hash of all that places the live copies (MultiMesh transform, variant,
  RT_REST_TRANSFORM). Equal: the tile keeps its records and its patch. Different: its blades are traced one by one until the
  tile has held still for 8 frames, then it is baked again.
- **Budget**: 512k triangles of new bakes a frame; a tile's first patch has 8M, as tracing the whole field one by one even for a
  few frames would size the TLAS and its record buffers for good.
- **Not patched**: variants with an opacity micromap, sets whose variants are not one mesh, tiles without instance data.

## Checking it
- `BERLENGA_TLAS_CPU_STATS=N` prints `RT_GRASS_PATCHES`: tiles and blades traced each way, patches baked.
- `RT_MEM_STATS=N` prints `grass_patches`, `patch_vertices_mb`, `patch_blas_mb`.
- On and off differ in noise (the shadow roulette hashes the instance): set
  `rendering/pathtracing/shadow_transmittance_roulette=0` on both sides for stills.
