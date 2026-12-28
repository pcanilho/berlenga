# Grass patches: one BLAS a rested tile (23 Dec)

Setting: `rendering/pathtracing/grass_patches` (on). Continues [grass-rest-variants.md](grass-rest-variants.md).

## Problem
A rested blade was a TLAS instance of its variant's BLAS. On the 4090 (build A22) the meadow counted 1,169,023 instances a
frame, 1,127,583 of them blades of 354 tiles. That counter took every blade slot, dropped blades too (it counts live ones
now); the bench's RT_MEM_STATS line counts 575,544 live ones (rest_live). A blade is 1 to 7 triangles, so:
- `mesh_lod` could not help: rested tiles never reach the level pick, and a blade has no triangles to spare.
- Every blade costs a TLAS leaf and an instance transition, and a field's blades overlap: a ray through the sward enters
  the box of every blade it passes.
- Each frame wrote a GPU record for each and rebuilt the TLAS over them (~3.8 ms), with 279 MB of TLAS, 183 MB of staging and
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
  RT_REST_TRANSFORM). Equal: the tile keeps its records and its patch. Different: the tile is traced as it was, old records
  with old patch, until the new patch is baked, and both change in that frame. Only when the MultiMesh's own copies change are
  its blades traced one by one, for the few frames until the new records are counted.
- **Budget**: 512k triangles of new bakes a frame; a tile's first patch has 8M, as tracing the whole field one by one even for a
  few frames would size the TLAS and its record buffers for good.
- **Not patched**: variants with an opacity micromap, sets whose variants are not one mesh, tiles without instance data.

## While the view moves
Found by a cold read on 23 Dec, before the 4090 run: a grass blade widens towards the camera and thins with its distance
(`view_facing`, `fade_band`), so every step of the camera changed every tile's records, and the field went back to an
instance a blade for as long as the player moved.
- **What others do**: an impostor is reused until the view turned by more than its error allows (Schaufler and Stuerzlinger
  1996, A Three Dimensional Image Cache for Virtual Reality,
  https://www.cs.princeton.edu/courses/archive/spr01/cs598b/papers/schaufler96.pdf). NVIDIA's guide (above): not every BLAS
  needs an update every frame, by its size and distance; spread the builds over frames.
- **The camera is part of a tile's records**: they are made from the camera's position at their last view update, and keep it
  until the direction to it can have turned by 0.05 rad seen from the tile's nearest point. Walking at 1.5 m/s that is every
  0.7 s for a tile 20 m away. A blade there is about 0.4 of a pixel wide, so the widening is off by under 0.03 of a pixel. The
  same camera gives the same records to the bit, so a change elsewhere in the material still hashes equal.
- **The band goes with that camera** (24 Dec): the blades thin over a ring round the field's centre, which follows the player.
  Read as it is now, it moved by a centimetre a step and gave every far blade a new width, so every tile hashed differently
  every 8 frames: walking, 1,638 to 1,836 patches (16 to 17 million triangles) were baked again per 60 frames. In a rest record
  the band is centred on the camera the record was made from: 341 to 439 patches (6 to 8.6 million). Only where that camera is
  the one the field follows (within 0.06 of its distance to the blade, a little over the 0.05 above).
- **What it does to the picture**: against tiles redone from the camera at every step, 14 frames of a walk differ by a mean of
  0.059 of 255 levels, before the change by 0.061, with no shift of tone (0.002) and the same change from frame to frame.
- **Everything else** vertex() reads (snow, trample) refreshes a patched tile at most every
  8 frames, and no tile is refreshed again while another waits for the bake budget, so all get their turn.
- **No compaction on the way**: a patch that replaces another isn't compacted, as every compaction moves a BLAS and every
  move writes the whole TLAS input again. Once the view stood still for 120 frames it is baked once more and compacted. While
  walking the patches take their uncompacted size.
- **A camera cut** (more than 5 m in one frame but not in the frame before, which would be speed; or a new view) is no walk: for 16 frames the tiles whose records are of the old camera
  are redone on the first patches' budget, and none waits its turn. Until its own bake a tile shows the old camera's blades.
- **Several views**: a tile's records follow the nearest view that lists it, and another takes over only when clearly nearer.
  Following each view in turn would redo every tile every 8 frames.
- **Precision**: a field's tiles share one node, so a tile can lie 8 km from its origin, where a float steps by 0.5 mm, an
  eighth of a blade's width. A patch's vertices are relative to a whole-metre point in the tile, which its TLAS instance
  carries.

## Checking it
- `BERLENGA_TLAS_CPU_STATS=N` prints `RT_GRASS_PATCHES`: tiles and blades traced each way, patches baked.
- `RT_MEM_STATS=N` prints `grass_patches`, `patch_vertices_mb`, `patch_blas_mb`.
- On and off differ in noise (the shadow roulette hashes the instance): set
  `rendering/pathtracing/shadow_transmittance_roulette=0` on both sides for stills.
- docs/bench/persistent_mm `--scene=rest --patches=on|off` (in tools/precheck.sh): nine tiles, one walked through, one hidden and
  shown, one moved, one mirrored, the material edited, the camera in and out again: five stills, 1 of 72,000 pixels differs
  with every BLAS moved (`RD_BLAS_COMPACTION_MOVE_ALL=1`).
- docs/bench/persistent_mm `--scene=walk` (in tools/precheck.sh): tiles 5 km from their node's origin, blades that turn to the
  camera and thin with distance, the camera walking past. No tile may be traced blade by blade from the first step to the
  last; before the fix all eight were. The still after the walk differs in 2 of 14,400 pixels from the blades one by one.
- docs/bench/persistent_mm `--scene=cut`, `--scene=views` (in tools/precheck.sh): 0 pixels differ 16 frames after the camera jumps to
  the tiles' other side, and with two viewports looking from both sides at once.
- `docs/bench/grass --dolly=M` with `BERLENGA_TLAS_CPU_STATS=10` shows the same in a whole field.
- Grass bench (320x180, lavapipe): 351,000 traced instances to 18,400; 96 of 57,600 pixels differ, 50 brighter and 46 darker:
  the blades' vertices are rounded in the tile's space instead of the instance's, which moves an edge under a ray now and then.
- Memory there: BLAS +208 MB, vertices and indices +63 MB; TLAS -122 MB, staging and keyed records -88 MB, cage
  records -30 MB.
