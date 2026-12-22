# Path tracer: shading normals that face away from the eye

## Problem (16 Dec)

Far grass in the path tracer read darker than raster, and darker than a supersampled raster
reference, once the two raster bugs were fixed (back-face soft normal, anisotropic frame not squared
to the normal-mapped normal). The remaining gap came from the path tracer's own guard,
`clampShadingNormal()` in `brdf_inc.glsl`:

- When the geometric normal faces the eye at less than `N.V = 0.4`
  (`RT_SHADING_NORMAL_CLAMP_THRESHOLD`), it lerps the shading normal towards the geometric normal.
- Far grass blades are seen almost edge on, so nearly every far blade falls under the threshold. Their
  soft normals (blended towards the ground) and fold normals are flattened back to the bare blade
  normal, which changes the look the material asked for, and lights the blade like a thin card.
- With the guard compiled out, a sign-split fold test with anisotropy went from raster/PT 2.5x to
  within 11%, and grass sun-only bands matched raster (ridge +1.6%, far +5%, mid -4%).
- Removing the guard outright is not an option: it exists because a shading normal facing away from
  the eye makes the reflected direction point into the surface, so BRDF sampling and evaluation
  return black or invalid values (the classic "black fringe" on strong normal maps).

## Research (latest first)

- 2024-2026: searched SIGGRAPH/HPG/EGSR 2024-2026, JCGT, NVIDIA RTXPT releases and the OpenPBR
  specification. No newer method for this problem was found. OpenPBR 1.1 (2025) only requires an
  orthonormal shading frame around the bumped normal; RTXPT keeps the threshold lerp this fork
  inherited. A 2026 paper on path tracing massive dynamic foliage (ACM, 10.1145/3820021) could not
  be fetched.
- Tokuyoshi, "Unbiased VNDF Sampling for Backfacing Shading Normals" (AMD, 2021): sampling only,
  keeps the backfacing normal and fixes the sample distribution. Does not change what is evaluated.
- Schussler et al., "Microfacet-based Normal Mapping for Robust Monte Carlo Path Tracing" (SIGGRAPH
  Asia 2017): exact and energy conserving, but replaces every normal-mapped BSDF with a two-facet
  microsurface (more work per hit, changed look on every normal map).
- Keller, Wachter, Raab et al., "The Iray Light Transport Simulation and Rendering System"
  (arXiv 1705.01263, 2017), appendix A.3 "Local shading normal adaption": reflect V about the
  shading normal; if the reflection goes below the surface, pull it just above the tangent plane
  keeping its tangential direction, and use the half vector of V and that reflection as the new
  shading normal. The normal changes only where it would fail, and only as much as needed. Used in
  production in Iray and MDL. This is what is built.

## As built

- `brdf_inc.glsl` `clampShadingNormal()`: with `RT_SHADING_NORMAL_ADAPT` defined, the Iray rule
  replaces the threshold lerp (lift 0.01 above the tangent plane). Back-facing geometry
  (`V.Ng <= 0`) keeps the shading normal untouched, as before.
- Setting `rendering/pathtracing/shading_normal_adaptation` (default true since 22 Dec, needs restart).
  Env `BERLENGA_PT_SHADING_NORMAL_ADAPT=0/1` overrides it for A/B launches.
- Raster is unchanged; it already clamps `N.V` per pixel.

## Results (lavapipe, 16 Dec)

Same build for every row (main b448f64573 + this change), switch by `BERLENGA_PT_SHADING_NORMAL_ADAPT`.

Test scene (`/tmp/anitest`: sphere, cylinder and plane with a sign-split fold normal map, anisotropy 0.8,
roughness 0.3, low sun ahead, black sky, PT 64 spp, linear luminance):

| | mean | highlight centroid |
|---|---|---|
| raster | 0.000279 | 190.5, 48.3 |
| PT, old lerp | 0.000085 | 141.8, 67.7 |
| PT, adaptation | 0.000254 | 189.3, 48.5 |
| PT, no guard at all | 0.000255 | 189.3, 48.5 |

The adaptation gives the unguarded result where the unguarded result is valid, and the old lerp was 3.3x too dark
with its highlight in the wrong place. A strong-tilt stress case (normal map tilt 1.0, roughness 0.05) shows no black
or invalid pixels with the adaptation (the old lerp left the surface almost black).

Grass bench (meadow bands, 240x135, 4 spp, linear; PT relative to the old lerp):

| band | sun only, 0 bounces | full light |
|---|---|---|
| ridge | +20% | -1% |
| far hill | -8% | -3% |
| far | +7% | -2% |
| mid | +10% | -0.4% |
| near | +1% | -2% |

In full light (sky light dominates) the change is within 3% in every band; the far raster-vs-PT gap that remains
(far +12%, far hill +23%, PT brighter) comes from the grass fibre sheen, which raster fades under a pixel and the path
tracer keeps at every distance. That is a material decision, not this guard.

Cost: a reflect, a dot and a normalize per hit in place of a lerp; 4090 job
`pc-jobs/next-batch-shading-normal-adapt.md` measures it and crops the meadow before any default change.

## RTX 4090 (22 Dec, build 891cb8a6): on by default

Grass bench meadow PT, 2560x1440 at 0.75 scale, `--fixed-fps 30`, two interleaved pairs (off, on, off, on):

| launch | frame median (ms) | PT trace (ms, settled blocks) |
|---|---|---|
| off 1 / on 1 | 95.48 / 95.33 | 38.90 / 37.84 |
| off 2 / on 2 | 100.61 / 100.61 | 40.09 / 37.87 |

- Speed: no cost (trace equal or 1-2 ms lower with it on). Memory: process video memory within run-to-run spread
  (7.17-7.78 GB on both sides).
- Image: same-state launches match at 36.5-36.7 dB (PT noise); on vs off 30.3-30.4 dB in both pairs, so the change
  is real and repeatable. It sits on leaf cards and grass-blade edges at grazing views; the far-grass bands read
  1-1.5% darker. At 100% crop no black fringes, no sparkle, normal detail kept. Defaults flip on passing 4090 lines
  (standing rule, 22 Dec).

