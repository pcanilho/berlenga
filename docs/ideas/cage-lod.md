# Cage level of detail: fewer tet instances where the sway error allows

Follows [tetrahedral-cages.md](tetrahedral-cages.md). On the 4090 bamboo meadow (rerun on fd7d944c, 7 Dec), turning
`tet_cages` on raised path tracing from 166 to 251 ms: the trace went from 64 to 135 ms, and the cage pass (with
the acceleration structure builds that share its timestamp bucket) took 12 ms. Every caged copy puts all its tets in
the TLAS: one instance per tet per copy, about a thousand per bamboo grove.

## Sources

- Gruen, Benthin, Kern, McAllister (AMD), Ray Tracing Massive Amounts of Animated Geometry, HPG 2026
  (DOI 10.1145/3820014; authors' version on GPUOpen). One DXR instance per tet, no grouping. The paper says the
  method trades higher traversal cost for cheaper updates, that multi-level instancing would help that balance, and
  that cage resolution is a quality and cost trade-off. Their demo of 25k plants traces about 500 M triangles at
  60 fps only "after LOD selection": cages at different resolutions per plant. It gives no selection rule.
- NVIDIA, Real-time Path Tracing of Massive Dynamic Foliage, HPG 2026 (DOI 10.1145/3820021; summarised by Jon
  Peddie Research). Beyond an animation cutoff, plants become rigid instances. LOD steps are chosen by screen-space
  error: 1 px for edge collapse, 4 px for opacity micromaps and instance merging. Crossfading motion settings hides the
  switch.
- Nanite and cluster LOD in general: a level is picked when its geometric error, projected to the screen, is under a
  pixel threshold.

No source published a selection rule for cage resolution. The NVIDIA paper's rule (projected error under a pixel
bound, rigid past a cutoff) is the newest one for animated foliage, so we apply it to the cage.

## Method

Each caged surface gets a ladder of levels that share its rest mesh:

- L0 is today's cage.
- L1 and L2 use the same grid origin with cells 2 and 4 times larger. Their corners are therefore corners of the fine
  grid, and they keep their own pieces and per-tet BLASes.
- R is rigid: one instance whose BLAS holds all of L0's pieces. It is mapped by one affine taken from a reference tet
  of L0, the one nearest the bottom of the mesh (plants sway about their roots).

One capture serves every level. The point mesh holds the union of the levels' corners. Each corner takes its nearest
mesh vertex's vertex() inputs, as before.

Error per copy, measured each frame in the cage pass on the GPU:

- For each L0 corner c and each coarser level k, the level's interpolation at c is precomputed at build time: four
  corners and barycentric weights. For R, these come from the reference tet, extrapolated.
- e_k = max over c of |O (P_c - sum w_i P_i)|, where P are the captured corners and O maps to trace space. This is how
  far level k's piecewise-affine motion strays from L0's at the fine corners.
- Tolerance: tol = pixel_error x d x 2 tan(fovy / 2) / target height. Here d is the copy's nearest captured corner's
  distance to the camera, and pixel_error is a setting with a default of 1 px.
- The pass writes each job's errors and its distance. They are read back asynchronously (a few frames late), and
  the CPU picks the copy's next level: the coarsest with e_k <= tol, or e_k <= 0.75 tol when that means going
  coarser (a margin for the latency and a growing sway). A copy starts at L0 until its first errors arrive. Copies
  are keyed by surface and drawn instance.
- The job then gets exactly its level's records, so both the TLAS build and the trace shrink.
- A copy that is not captured this view (traced at rest) uses R on the CPU: one instance instead of every tet.
- A first version picked the level on the GPU and left the unused slots inactive (BLAS address 0). It crashed
  llvmpipe inside the trace whenever measured picks mixed levels. Forced, mixed and per-frame-changing levels did not
  crash it, and read-back showed valid records, custom indices and masks. That was not explained. The CPU pick also
  shrinks the TLAS build, so it is the design.

What it should give, for a 13 m bamboo culm swaying 1.5 m (7 m/s):

- A piecewise-linear cage with n cells along a bend strays by about D / (4 n^2), where D is the largest move.
- The fine cage has about 12 cells along the culm (3 mm). L1 has 6 (1 cm) and L2 has 3 (4 cm).
- At 1 px and 1440p x 0.75, L1 is good past about 9 m and L2 past about 33 m.
- Caged copies are all past the 10 m rest distance, so most should drop from about 1000 tets to 30-150.
- Rigid R needs the whole sway under a pixel, so it starts past about a kilometre.

Real plants also differ in phase from culm to culm, which a coarser grid averages. The measured e_k covers that.

## Switches and proof

- `rendering/pathtracing/tet_cage_lod` (on) and `rendering/pathtracing/tet_cage_lod_pixel_error` (1.0).
- Env `RT_CAGE_LOD=-1` keeps L0, and `RT_CAGE_LOD=0..3` forces a level, for A/B in one build.
  `RT_CAGE_LOD_STATS=N` prints copies per level every N frames.
- Cloud: the cages bench compares L0 with LOD at 100% crop (expect at most single pixels), and forced levels show
  that the ladder works. Lavapipe's trace does not show instance cost (rest 24 ms against cages 23 ms on the bench), so
  the trace gain needs the 4090.
- 4090 lines (next-batch-cages.md), one launch per setting, bamboo at 1440p:
  - cages off;
  - cages L0;
  - cages LOD;
  - cages forced R.
  Forced R tells whether the trace cost is instance count (it falls to near cages-off) or something else, such as
  the partitioned TLAS's global partition on the Mega Geometry branch.

## Memory

L1 and L2 clip fewer pieces than L0, about 1.1 to 1.3 times the source triangles each. R adds one BLAS over L0's
pieces. Per unique caged surface that is about 2.5 to 3.5 times the source triangles in piece meshes and BLASes,
shared by every copy. A 650k-triangle bamboo grove mesh comes to about 160 MB. `RT_CAGE_LOD_LEVELS` (default 2)
caps the coarse levels.

## Later

- A switch moves the surface by at most the tolerance, so at 1 px it is under a pixel. A coarser switch needs a
  quarter of margin. If a 4090 clip shows flicker at the thresholds, add a hold time.

## Render-thread cost (A9, 22 Dec)

On A9 (891cb8a6) the bamboo meadow PT went from 96 to 144 ms with `tet_cages` on. The main-queue GPU profile stayed
at 58 ms. `BERLENGA_TLAS_CPU_STATS` showed the cost on the render thread instead: geometry rows (one per TLAS entry,
rebuilt and uploaded whole every frame) went from 963 k to 2.2 M, and their step (finalize) from 20.6 to 43.6 ms a
frame. The TLAS doubled (481 to 982 MB). With cages off the meadow still builds 160 cages, because the capture budget
is over (estimate 14.8 GB against 1 GB), so part of the 963 k is cage rows too.

`RT_TLAS_ROWS` (printed with `BERLENGA_TLAS_CPU_STATS`) counts rows per caller. On the lavapipe grass bench nearly
all rows were shared cage entries: every MultiMesh tile pushed the tets of every cage level once, although the cage
pass writes one level's records per copy and most copies sat at the rigid level. Three fixes:

- Rows only for levels in use. A tile pushes a level's rows when its first copy uses that level; a copy with its own
  entries (it moves) pushes only its level's. `entry_base` sits the level's offset below its first row, since the
  cage pass adds that offset.
- Off-view copies (neither in view nor shadowing it, `_rest_view_sees()`) pick their level as if
  `tet_cage_lod_off_view_scale` (8) times farther. This is the forest demo's `outOfFrustumDistanceMultiplier`
  (default 8, forest_3_register_plants.comp.glsl): only bounce rays see such copies.
- A new off-view copy starts at the rigid level; one in view starts at L0 as before, so it only ever gets coarser.

Under `BERLENGA_TLAS_CPU_STATS=N` the TLAS fill also prints `RT_TLAS_MM` (the MultiMesh step by phase, and expanded
surfaces and copies by kind), `RT_TLAS_GATHER` (gather by phase) and `RT_TLAS_KEEP` (why each listed instance kept
its persistent slot or not). On the grass bench every MultiMesh instance has no slot: only MultiMeshes whose copies
the CPU writes get one, so GPU-written, merged and rest-variant MultiMeshes are gathered and expanded again every
frame, even under a still camera.
