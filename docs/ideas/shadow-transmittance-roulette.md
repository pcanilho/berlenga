# Shadow rays through thin casters: Russian roulette on the light they carry

Setting `rendering/pathtracing/shadow_transmittance_roulette` (rt_param 127, read every frame, 0 = off).

## Problem

Back-lit grass blades, leaves, glass and blended casters do not block a shadow ray. Each one filters it: the any-hit
(or the shadow callable, or the inline query) runs the caster's material and multiplies the ray's light by what the
caster lets through. The ray goes on until less than 1e-3 of the light is left. A meadow blade lets through its albedo
times its back light, about 0.05 in green. So a shaded point under a low sun runs the blade material on about three
blades per shadow ray, and every one of those is a full `fragment()` of the grass shader, mud, frost, snow and
wetness included (see docs/ideas/inline-shadow-rays.md: grass shadow is BACKLIGHT from `fragment()` state, so no
data-only test or opacity micromap can stand in for the call).

## What the field does (latest first)

- NVIDIA, "Real-time Path Tracing of Massive Dynamic Foliage" (van Antwerpen, Gautron, Biddulph, Kubisch, Schmid,
  Stich, HPG 2026, doi 10.1145/3820021): one shadow ray per hit. Partial coverage is dithered into two-state opacity
  micromaps (each micro-triangle fully opaque or fully clear), so the shadow ray runs no any-hit at all. That is
  coverage taken stochastically in space, then denoised.
- AMD, "Ray Tracing Massive Amounts of Animated Geometry" (Gruen, HPG 2026): primary and shadow rays only, opaque
  foliage in cages. It has no transmittance.
- Sun, Georgiev, Fei, Hasan (Adobe, 2025), "Stochastic Ray Tracing of Transparent 3D Gaussians": each candidate is
  accepted with probability equal to its opacity, from a hash of the position, not a running state. The ray then ends
  at the first accepted hit, instead of sorting and blending every layer.
- Enderton, Sintorn, Shirley, Luebke 2010, "Stochastic Transparency": coverage as a coin flip, unbiased in
  expectation.
- Russian roulette on throughput (Arvo and Kirk 1990), and on transmittance in volumes (Novak et al. 2014, residual
  ratio tracking). Below a threshold, keep the path with probability p and divide it by p. The estimate stays
  unbiased.

## Design

- **Deterministic above the threshold.** A ray carrying more than the threshold filters exactly as before. A single
  leaf's or pane's tinted shadow gets no noise, because the noise only enters shadows already darker than the
  threshold.
- **Roulette below it.** The ray goes on with probability light / threshold, its light divided by that probability.
  Otherwise it stops there, blocked. Through a meadow, a ray past one blade (0.05 left) goes on one time in five at
  0.25, so it runs about 1.25 blade materials instead of 3.
- **One function decides everywhere.** `rt_shadow_transmittance_goes_on()` in `raytracing_common_inc.glsl` serves
  the any-hit body (shared with the shadow callable) and the inline query. Its draw hashes the ray (origin,
  direction, frame) and the candidate (instance, geometry, primitive), so any traversal order decides alike and a
  frame repeats exactly. The light is rounded to the payload's half floats before and after, so traced and inline
  rays see equal values.
- **Off is the old path, exact.** At 0, the 1e-3 test runs on the same unrounded value as before.
- **Not touched:**
  - The raster volumetric fog's ray query (`raytracing_shadow_query_inc.glsl`), which has no rt_params.
  - The sky's visibility ray, which passes nothing it would stop at.
- **Stacked work.** PR 489 (batched shadow callables) adds a third inline site. Whichever of the two lands second
  calls the same function there.

## Proof (lavapipe)

Bench `docs/bench/shadow_rays --scene=forest --custom --solid-blade`: 4000 cards drawn with the grass blade's shader,
back light only and no cut-out (as the meadow's blades).

Results, 480x270:

- 64 spp, mean pixel value: off 111.4904, roulette 0.25 traced 111.4876, roulette 0.25 inline 111.4876. Traced and
  inline with the roulette on are identical (0 pixels differ). Off vs on: 47.7 dB.
- Against a 256 spp reference (mean 111.7095): off at 64 spp 33.48 dB, on at 64 spp 33.33 dB. The bottom 40 rows (the
  shaded ground under the cards): reference 136.38, off 136.03, on 136.03. Unbiased, a little more noise.
- 16 spp traced, frame time: off 3374 ms, 0.25 2646 ms (-22%), 0.1 2769 ms (-18%). Inline with the roulette off:
  3063 ms.
- With the default `--custom` blade (alpha scissor, no transmission) on and off are byte-identical: only casters that
  filter light take the roulette.

## 4090

`pc-jobs/next-batch-shadow-roulette.md`. In one launch on the meadow, the roulette is off, then on at 0.25, then on
at 0.1, twice each, at the meadow's realtime settings. The line compares PT trace time and the image (perf_gate) at each setting.

Result (A9 891cb8a6, M1 meadow PT 2560x1440 at realtime 0.75, two pairs in one launch, 22 Dec): PT trace 222.05 and
222.15 ms off, 187.27 and 191.31 ms at 0.25 (-15%), 190.26 and 196.87 ms at 0.1; video memory the same; image means
inside the same-setting spread and no visible noise at 100% crop. The launch ran in a heavy trace state (see
fork/pc-results 22dec judge_A9_M1_meadow.md), so the share may differ in a normal frame; the gain is far outside the
+-4 ms spread. Its stills were different moments, so they do not settle the noise either. Default 0.25 for now: a clean
meadow launch decides (next-batch-default-flips.md section 5), and it goes back to 0 without a gain there.
