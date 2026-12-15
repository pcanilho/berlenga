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

## Checks
- Cages bench `--mode=rigid --budget=1 --face-grove`: 0 cages, columns past the budget distance rigid.
- Grass bench: budget_over, pending drain, PT still vs captured at 100% crop (only lean binning differs), bamboo sway
  radius back.
