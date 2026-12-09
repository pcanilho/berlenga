# ORCA: a radiance cache rebuilt every frame

Source: Jon Greenberg (EA SEED), "Speeding up Path Tracing via ORCA (Online Radiance Cache Acceleration)", SIGGRAPH
2026 Advances in Real-Time Rendering in Games (slides r3.4 with speaker notes,
https://advances.realtimerendering.com/s2026/index.html). Its building blocks: Binder et al., "Fast Path Space
Filtering by Jittered Spatial Hashing" (SIGGRAPH 2018 talk) and "Massively Parallel Path Space Filtering" (2021),
NVIDIA SHaRC (our current cache, docs/ideas/pt-bounce-cost.md). Status of the source: integrated in four EA path
tracers, F1 25 on PS5 Pro (38.4 -> 7.4 ms path tracing at 1080p), not shipped yet.

## What ORCA does (from the slides)

- Pixels are split each frame into **sparse** pixels (about 1 in 16, 6.25%, picked with blue/FAST noise) that trace
  full paths, and **reconstruction** pixels that trace only to the first indirect hit and read the cache there.
- The cache is a GPU hash map of voxels keyed by **position and incoming direction** (octahedral, 4 bits a axis: 256
  direction slots), a second hash as checksum, linear probing. Only the sparse paths' **first indirect hit** goes in,
  with the light of the rest of its path (the suffix); later vertices stay out so thin walls do not leak.
- Every hit goes into voxels at **all sizes** of a fixed range (powers of 8, six sizes); the radiance aggregates as the
  mean per voxel (16.16 fixed point, then packed). A lookup tries the smallest voxel first and grows until it finds
  one: misses fall under 1-2%, and are either traced in full or left black for the denoiser.
- **No temporal history**: the map is cleared and rebuilt every frame (build, then read: two phases, since a voxel
  cannot be locked while it fills). Lighting and moving objects are right in the frame they change.
- Optional: lookup dithering (jittered quantisation on find, not insert) hides voxel shapes in sharp reflections;
  specular heuristics raise the sparse rate where the lobe is specular, renormalised to a fixed path budget; firefly
  clamp before store.
- Cost on Xbox Series X, 864p: 14.2 ms of path tracing -> 5.0 ms (basic) / 7.3 ms (balanced specular budget). The
  largest remaining cost is the reconstruction rays themselves.

## Against our bounce cache

| | Our cache (PR 440 + 449) | ORCA |
|---|---|---|
| History | 64-sample running mean, stale after 32 frames | none, rebuilt each frame |
| Key | position cell (size by camera distance) + normal axis/side | position at 6 fixed sizes + incoming direction |
| Coverage | one cell size per point; reads need 4 samples | hierarchy: a coarser voxel answers where a fine one is empty |
| Training | 1 pixel in 16 (every bounce), up to 4 vertices, ends in the cache | 1 in 16, first hit only, full path |
| Read | bounce-1 (and later) rough hits, before the material | first indirect hit, before the material |
| Light past max bounces | yes (training paths end in the cache) | no (F1 pairs it with SHaRC for tails) |
| Lag under changing light | several frames | none |

So the per-frame path cost is about the same (both end most paths at the first bounce hit without running its
material): RAY_PATH_FOOTPRINT and the early read already give ORCA's reconstruction step. ORCA's win for us is
correctness under change (moving sun, lights switched, objects moving, disocclusion: no lag, no stale cells) and a
direction-aware answer (view-dependent surfaces), at the price of multi-bounce light and a per-frame build.

## Plan (built behind rendering/pathtracing/radiance_cache_per_frame, off by default)

1. Two phases per sample run (render_forward_clustered_pt.cpp): RTLaunchBand gains `orca_phase`; phase 1 traces only
   the sparse pixels (one per 4x4 tile, its place in the tile drawn per frame: stratified, as SHaRC's 5x5 block),
   phase 2 only the others. One raytracing list each, so phase 2 sees phase 1's writes. The map is cleared once a frame.
2. Map: the radiance cache buffer (binding 45, 16 MiB) in a second layout, 2^19 entries of 8 uints (checksum, RGB
   sums, count). The per-frame cache replaces the history cache while on (no new binding or rt_param).
3. Insert (phase 1, raygen, at the path's end): the first bounce hit, its incoming direction and its suffix light into
   all 6 sizes (x8 each from 1/16 of the history cache's cell, so 1.6 cm to 512 m near the camera and doubling with
   each octave of distance past 8 m, as ORCA starts near a G-buffer pixel's size), with atomic adds; fixed point scaled down 4x a size so coarse voxels cannot
   overflow, rounded stochastically so the mean stays unbiased. This drops ORCA's three-step "downrez" (the coarse
   voxels' atomics contend instead; to measure on the 4090).
4. Read (phase 2, closest hit, before the material): a first bounce hit after a diffuse-lobe scatter looks up its
   voxels from small to large (dithered), and the path ends with the mean. A miss, or a glossy-lobe path, traces on in
   full (ORCA's "trace the failing paths"; our stand-in for its specular sparse heuristic).
5. Environment fog: on main alone ORCA is off under fog (the records would hold the segment's fog). With PR 439, whose
   cache records strip the segment's fog (rt_env_fog_at()), ORCA runs under fog: the map holds fog-free light and the
   early end lays the reading ray's segment fog over it; fog-disabled surfaces neither insert nor read. That version
   is the stacked branch claude/orca-radiance-cache-int-1796771067 (its own commits over the integration tree are the
   resolution against PR 439 and PR 455), and the meadow, which has distance fog, needs it.

Tests: setting off byte-identical; room shot against the 8-bounce reference (as the every-bounce check); a lighting
change (light toggled) to show the lag our history cache has and ORCA does not; 4090 grass bench nofog A/B and still.

## Results (lavapipe, 960x540, room shot --gloss=0.25)

- Setting off: byte-identical to main 5dad70cf (--spp=2 --frames=3, radiance_cache:0). With the history cache on,
  main itself is not repeatable launch to launch (2% of pixels differ, atomics); branch vs main differs the same.
- Unbiased against no cache: 16 spp mean 13.78 (ORCA) vs 13.77 (no cache), blurred PSNR 39.8 dB between them.
  ORCA holds no light past the bounce limit, so it is darker than the every-bounce history cache by design.
- Coverage: a debug build painting every ended path red: 61% of pixels end at their first bounce in the map
  (the rest are the 1-in-16 sparse pixels, glossy-lobe paths and misses).
- Lag (showcase --light-recolor=N, new flag: every light turns blue at frame N; capture at frame 24, change at 22,
  4 spp, compared with the same run blue from frame 1): history cache red/blue 1.48 vs 0.49 settled (34.1 dB: the old
  light still fills the room two frames later); ORCA 0.486 vs 0.486 (98.9 dB: right in the frame it changes); no cache
  identical.
- Speed: not measured on lavapipe (CPU timing drifts 10-20%); the 4090 A/B is in
  pc-jobs/next-batch-orca.md (trace pass ms on vs off, the history cache as the third arm).

## 4090 meadow (9 Dec, d5117884) and the overhead cut

The 4090 run (pc-results/9dec/judge_d5117884_meadow.md): ORCA +2.7 ms trace against the history cache at both 0.75
and 0.333 (frame 61.3 vs 58.6 ms); the cache itself saves 8.3 ms against none. Two changes:

1. Compacted sparse pass: phase 1 launches one thread a 4x4 tile (RT_LAUNCH_ID maps it to the tile's sparse pixel,
   rt_launch_pixel(); push constant words 6-7 carry the frame's width and the draw's seed), instead of a full-frame
   launch where 15 of 16 lanes returned at once and each warp ran as long as its two full paths. Lavapipe trace pass
   (room, 1 spp, interleaved): 667-700 ms before, 444-511 after.
2. The history cache beside ORCA, as F1 pairs ORCA with SHaRC (the talk's Q&A: SHaRC adds path tails; ORCA's sparse
   paths do double duty as SHaRC's training paths). The map moved after the history cells (RT_ORCA_BASE; the buffer
   grows by 8 MiB only once ORCA is wanted); with ORCA on, the sparse pixels are the history cache's training pixels
   (same one in sixteen), their tails end in it, so the map holds light past the bounce limit, and the paths ORCA
   misses (glossy lobes, misses) read it at any bounce as before. With rendering/pathtracing/radiance_cache off,
   ORCA runs alone (the earlier behaviour).

Lavapipe (room, gloss 0.25): setting off byte-identical to main f8589c56. 16 spp: ORCA + history 16.14 vs history
15.97 (39.9 dB). Trace pass 1 spp: history 386-401 ms, ORCA + history 446-447 ms (lavapipe's 8-wide SIMD hides most of
the warp waste the 4090 pays). Lag (change 2 frames before): history alone R/B 1.48 vs 0.49 settled; ORCA + history
1.06 vs 0.47 (the first bounce is fresh, the tails from the history cache lag: this room is lit mostly by bounces);
ORCA alone was exact. Both modes go to the 4090 (meadow_orca.txt).

