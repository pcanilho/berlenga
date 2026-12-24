# Grass rest variants in the path tracer (15 Dec)

## Problem
Grass blades are built in vertex() from a unit strip, so their shader can't rest (`rt_vertex_far_rest`): every tile is
captured once and held, and counted as "never rest" before the capture budget. Lavapipe grass bench (160x90, wind,
PR 528 head): never-rest reserve 505 MB est x 1.92 = 970 of the 1005 MB budget, so budget_over from frame 1 and every
plant that could rest does past 0.8 m (bamboo and herbs lose ray sway). Stills wait for ~2,300 tiles x 66k triangles
of first builds at 500k triangles a frame (~8 tiles a frame).

## What shipped titles do
- Alan Wake 2: one BLAS per animation variant of a plant (3-4 variants), instanced.
- NVIDIA, Real-Time Path Tracing of Massive Dynamic Foliage (HPG 2026, 10.1145/3820021): plants turn rigid past an
  animation cutoff.
- AC Shadows: no moving vegetation in rays.
- AMD tetrahedral cages (HPG 2026): one shared BLAS per piece; for blade fields the cage costs more than the sway shows.

## Design (agreed with the vegetation thread through the coordinator)
- `render_mode rt_vertex_far_rigid`: a far rest that never takes a tet cage; past the rest distance off view, and past
  the budget's distance in view, the surface traces rigid instances.
- Vegetation: `IN_RT_REST` built-in (vertex() skips wind, trample, TIME, view facing), `rt_vertex_rest_variants`, and
  two vertex() outs: `RT_REST_VARIANT` (int) and `RT_REST_TRANSFORM` (mat4, blade frame: yaw, scale (w,h,h), hay
  shift, ground lift). Flattening (snow, lodging, flood, beds, mowing) is in by construction.
- Engine: (1) capture the N canonical variants once (INSTANCE_CUSTOM.x < 0 at identity, IN_RT_REST true), one BLAS
  each; (2) a record pass: the material's capture pipeline drawn one vertex per copy with IN_RT_REST true, writing the
  TLAS record tile x record x RT_REST_TRANSFORM over variant RT_REST_VARIANT's BLAS (variant < 0: mask 0); (3) hits on
  those records re-run vertex() with IN_RT_REST on the blade's own record, so colour and UV stay per blade.
- Nothing is reserved, captured or queued per far tile; 528's instancing traces them.

## As built (15 Dec, PR 536)
- Link: `RenderingServer.instance_set_rt_rest_variants(tile, Array[RID])`, N hidden one-copy MultiMeshInstance3Ds per
  blade mesh (custom = get_rest_variant_custom(i), layers 0). Tiles sharing the same RIDs share one set (keyed by their
  hash, ref-counted in the scene cull); freeing a tile unlinks it.
- The cull lists every linked set's variant instances for the path tracer itself (they are hidden) and hands the
  renderer the resolved sets (RTCullData::rest_variant_sets, null for a freed variant).
- Variant capture: the normal captured-MultiMesh path with no dependencies (frozen) and the IN_REST draw flag
  (IN_RT_REST reads a per-draw capture flag, so no shader version is added). Its merged BLAS and entry go to
  RenderRaytracing::rest_variant_geometry instead of the TLAS.
- Record pass: per tile, the capture pipeline drawn with the IN_REST and RECORDS flags; vertex 0 of each copy writes
  RT_REST_TRANSFORM's rows and RT_REST_VARIANT (16 words) to the arena, copied into the tile's own buffer (64 B a copy).
- Live list: right after the copy, rest_records_compact.glsl (one workgroup a tile, ordered scan, so the same on every
  run) lists the copies with one of the tile's variants and an invertible, finite transform (4 B a copy after the
  records); the count comes back by async read-back and the tile traces on its variants only from then on. A tile's
  variant set or its size changing (relink) starts it over.
- Refresh: records are double-buffered. The rest pose reads the world's maps through global uniforms, which can change
  every frame, so a tile keeps tracing its current records while one refresh at a time is recorded and counted, then
  swaps. Tiles without records go first (nearest first), then refreshes oldest first, under the per-frame budget.
- Far tiles whose records are on their way wait (pending) instead of taking a capture they would drop.
  Redone only when the node, records, material, globals or instance uniforms change (no TIME, no camera), nearest
  first, up to 2M copies a frame (the pass draws vertex 0 of each copy only). Unlisted tiles free theirs after 120 frames.
- Rest: a linked tile rests (distance and budget rules of rt_vertex_far_rest) only once its set's variants have BLASes
  and its live count is back; until then it keeps its capture. No cages.
- TLAS: multimesh_tlas_records.glsl rest variant jobs (level_count 0): world = node x record x RT_REST_TRANSFORM over
  the variant's BLAS from the variant table, one thread and one TLAS record per live copy: a dropped blade (negative
  variant) has no record at all. (Writing dropped blades as mask-0 instances crashed lavapipe's traversal, as inactive
  instances did for the cage LOD pick; they also cost TLAS rows.) One entry per variant and
  mirroring is shared by every tile of a set (RT_GEOM_FLAG_REST_VARIANT); the cage record table holds the row's tile
  slot, and the slot the table index of the tile's first row and its live list, so the hit takes the copy from the
  live list (row minus first row). (It used to hold slot << 16 | copy, which capped a tile at 65536 copies
  without a check; a far ring tile's n x n cells can pass that at meadow densities.)
- Hit: FLAG_REST_VARIANT reads the rest tile table (RaytracingParams::rt_rest_tiles: instance data address, layout,
  records address) for the copy's own record and RT_REST_TRANSFORM, sets IN_RT_REST true and runs vertex() on the
  variant's captured rest inputs with MODEL_MATRIX = node x record (the traced transform times RT_REST_TRANSFORM's
  inverse), as raster has it.
- Memory per rested copy: 68 B of records and live list + one TLAS instance (64 B) per live copy, against a captured
  tile's points and BLAS.

## Checks
- Cages bench `--mode=rigid --budget=1 --face-grove`: 0 cages, columns past the budget distance rigid.
- Grass bench: budget_over, pending drain, PT still vs captured at 100% crop (only lean binning differs), bamboo sway
  radius back.

## Settled variants are kept (24 Dec)
A meadow lists 2,048 variants, each captured once and then held; gathering, resolving and merging them again found the
same geometry every frame. `RenderRaytracing::_keep_rest_variant()` now keeps an entry of `rest_variant_geometry` while
what it was filled from holds: the instance's generation and only surface, the capture binding's entry with no capture
asked for this frame, that entry's bake, copy count and BLAS, and the mesh's version. A variant is kept from the second
build after its capture (the first may still hold the previous positions for motion vectors), and never with a micromap,
which must be asked for in every frame it is used. A variant no build lists goes in the same build, as before.
`BERLENGA_PERSISTENT_VALIDATE=1` gathers all of them and prints a mismatch where a kept one would have differed.
