# Path tracer bounces: light rays per bounce vertex and reordering by where a path ends

Note, 13 Dec 2026. Part of the 60 fps path tracing roadmap ([realtime-path-tracing-budget.md](realtime-path-tracing-budget.md)),
after [pt-bounce-cost.md](pt-bounce-cost.md), [orca-radiance-cache.md](orca-radiance-cache.md) and
[pt-bounce-hit-groups.md](pt-bounce-hit-groups.md).

## Problem

On the 4090 meadow (9 Dec, a8a59ab5, 0.75 of 2560x1440) the trace is 33.1 ms, of which the bounces are 22.0 ms and the
camera's hit with its light samples 11.1 ms ([engine-frame-budgets.md](engine-frame-budgets.md)). Already on main for
the bounces: SHaRC's rules at every bounce, the cache read before the material, ORCA (off), bounce hit groups, the
closest hit register cuts, the single shadow site traced at the end of the hit, and SER with two material bits.

## What a bounce pays (lavapipe counters, grass field)

Local debug counters (not committed) in the closest hit and the shadow site, grass bench `--terrain-material
--wind=0,0` under its fog, 480x270, 1 sample a pixel, settled cache, per frame:

| | per frame | share |
| --- | --- | --- |
| Camera hits shaded | 70.6 k | (the rest of the 129.6 k pixels see the sky) |
| Bounce hits | 44.1 k | 100% |
| ended in the cache before the material | 14.3 k | 32% |
| path footprint shorter than half a cell (segment under 12.5 cm in grass) | 20.9 k | 47% |
| cell without enough samples yet | 7.8 k | 18% |
| training pixel, traced on | 0.9 k | 2% |
| Bounce hits shaded in full (material, light samples, next ray) | 29.9 k | |
| Shadow rays to the sun or a lamp | 99.9 k | one per shaded point |
| Visibility rays to the sky (sky light sampling) | 97.6 k | one per shaded point |

So every shaded point traces two light rays, and 30% of the shaded points are bounce points, which only ever add
light that is then scaled by the albedo of the surface before them. The largest bounce share that shades in full is
the short segments between grass blades, which no 25 cm cell may stand for; ORCA's fine voxels (from about a pixel)
are what can end those, and its 4090 meadow line is queued (next-batch-orca.md, section C).

## What others do (latest first)

- Capcom, "Implementing Real-Time Path Tracing in RE ENGINE for Resident Evil Requiem and PRAGMATA" (GDC 2026):
  two or three shadow rays at the first bounce, **one at the second and later bounces**; streaming RIS over all
  lights with a simplified BSDF for the candidates; a naive SER port was slower than none (23.5 vs 21 ms on their test)
  until coherence and instruction cache stalls were fixed.
  https://www.docswell.com/s/CAPCOM_RandD/5DM2NL-gdc2026-implementing-real-time-path-tracing-in-re-engine
- Khronos, "Boosting Ray Tracing Performance with Shader Execution Reordering" (Nov 2025): coherence hints should
  carry what the hit object does not, such as material flags and **early-exit conditions (last bounce, Russian
  roulette termination), which can be the most significant bit**; use the fewest bits.
  https://www.khronos.org/blog/boosting-ray-tracing-performance-with-shader-execution-reordering-introducing-vk-ext-ray-tracing-invocation-reorder
- NVIDIA, "Path Tracing Optimization in Indiana Jones: SER and Live State Reductions" (2025): the reorder's hint is
  `bounceNum == bounceId + 1` (whether the loop ends at this hit), as the SER whitepaper advises; 38% to 70% active
  threads a warp.
  https://developer.nvidia.com/blog/path-tracing-optimization-in-indiana-jones-shader-execution-reordering-and-live-state-reductions/
- NVIDIA SER whitepaper (v1.0): an approximate hint is better than none, since reordering affects speed, not results.
- Background: Veach's one-sample model for combining strategies (thesis, 1997, 9.2.4); resampled importance sampling
  (Talbot, Cline and Egbert, EGSR 2005).

No 2025-2026 source traces more than one light ray at a later bounce in a shipped real-time path tracer.

## Built

1. **One light ray per bounce point** (`rendering/pathtracing/bounce_light_selection`, read every frame, off by
   default, RT_MATERIAL_FEATURE bit 512). At a point reached after a diffuse bounce, the light sample (sun or lamp,
   queued by the single shadow site) and the sky's sample are both drawn and weighed as before; then one is kept
   with a probability proportional to its unshadowed light (Rec. 709 luminance) and divided by that probability,
   and the other's ray is never traced (`rt_shadow_select_sky()`). The two are terms of one sum, so the estimate stays
   unbiased and the sky's multiple importance weight against the bounce ray is untouched. The camera's hit and points
   seen through mirrors keep both rays. Needs `shadow_single_site` (on by default). With it off the shaders draw the
   same random numbers in the same order as main.
2. **SER termination hint** (`rendering/pathtracing/ser_termination_hint`, read every frame, off by default,
   RT_MATERIAL_FEATURE bit 1024). Before the reorder, the raygen runs the closest hit's cheap tests for an early end
   on the hit object's distance and point (`rt_ser_hit_ends_early()`): ray kind, bounce count, the path's footprint
   against the cell, training pixel, ORCA's reconstruction pass. The result is the hint's third and most significant
   bit, so threads that will read a cell and return share warps apart from those that run the material, its light
   samples and the next ray. The cell's sample count and shiny marks need the normal and stay with the hit, so the
   hint is a prediction; the image cannot change. On the grass field 32% of bounce hits end early and 68% shade in
   full, a mix that splits warps today.

Tried and dropped: tracing the sky's visibility ray from the single shadow site at the end of the hit (with the light
samples' rays) rather than mid-hit. RADV (navi31 null device, the grass field's base closest hit at its real RT_FLAGS
0x2007f902): stack 640 to 672 B and more instructions, since the end-of-hit loop then holds two trace sites.

## Results (cloud)

- Registers, RADV null device, base closest hit, RT_FLAGS 0x2007f902 (local spec constant option in
  tools/rt_shader_stats), main -> branch: camera group 60.4 k -> 60.7 k instructions, spilled VGPRs 3709 -> 3717,
  stack 1040 -> 1024 B; bounce group 54.5 k -> 54.9 k, 3430 -> 3493, stack 1008 -> 992 B. (Earlier draft with a
  dynamic queue index: bounce group spills +14%; constant indices fixed that.) With the default spec constants (0
  bounces) the shaders are unchanged: the code is in the bounce path only.
- Lavapipe materials bench (clearcoat, backlight; 320x180, 4 spp, 24 frames, SER, radiance cache and light
  visibility memory off, run to run byte-identical): selection off vs main byte-identical (0 px); on vs off 52.3 and
  50.2 dB, means equal to 0.004 of 255.
- Lavapipe grass field (480x270, 8 spp, 6 frames, settled cache, two pairs in one launch): image means equal within
  the pairs' own spread (base 78.72/88.07/80.72 and 78.82/88.18/80.90, on 78.89/88.26/80.88 and 78.67/88.01/80.63);
  noise run to run unchanged (base vs base 20.49 dB, on vs on 20.52 dB). Rays a frame: light rays 757 k -> 716 k,
  sky rays 740 k -> 613 k, so 11% fewer of all light rays, about one ray fewer at 85% of the bounce points.
- The SER hint: lavapipe has no invocation reorder, so it is compile-checked only (precheck's shader pass); speed
  and parity are the 4090's.

## 4090 lines (to the grouped plan through the coordinator)

Same launch, per-frame settings, meadow PT at 0.75 as in next-batch-meadow-shots.md:

- `bounce_light_selection` 0/1 interleaved x2: PT trace pass ms, settled frames; crops at 100% of grass and bamboo
  under RR, on vs off and off vs off.
- `ser_termination_hint` 0/1 interleaved x2: PT trace pass ms; image must equal off within the run-to-run floor.
- Both on, once, for the sum.

23 Dec, 4090, meadow PT at 0.75, two launches (base 44.3-44.9 ms): the hint 41.7 and 42.5 ms, the selection 46.6 and
46.5 ms. Valley PT GPU time 89.5-90.4 ms: hint 87.2, selection 89.7. So the hint is on by default and the selection
stays off: fewer rays, but the choice costs more than the ray it saves.

## 24 Dec 2026: one place for both rays

**Why the selection was slower.** Taken from the code, not measured: the choice between the light and the sky falls per
pixel, but the two rays were still traced from two places in the closest hit, `rt_shadow_resolve()` for the light and
`rt_sky_visibility()` for the sky. The GPU runs pixels in groups of 32, and a group runs every trace that at least one of
its pixels needs. With a chance near one half, nearly every group holds both choices, so it still waited for both traces
and paid for the choice on top.

**What the reference does.** NVIDIA's RTX Mega Geometry forest demo (`raytrace_beauty_gi.rgen.glsl`) draws one direction
from sun and sky together and sends it through one ray query, `shadowRayVisible()`, noted there as the single call site.
RE Engine (GDC 2026) traces one light ray at the second and third bounce.

**Built.** With `bounce_light_selection` on, a sky sample that is kept takes the light's place in the shadow queue
(`rt_shadow_queue_sky()`), and one that has no light to compete with goes there too. The queue's one trace takes its mask
and ray flags per ray, so the sky's ray keeps the bounce ray's mask, its two-state micromaps and its rule that everything
stops it. The estimate is the one from before. The camera's hit and mirrors keep both rays, which would show as noise
there. With inline shadow rays the lights' queries stay inline and the sky's ray keeps its own trace, so this gains
nothing in that mode. Off by default until the 4090 says otherwise.

**Cloud check.** Materials bench (clearcoat, 320x180, 8 spp, 3 bounces, 12 frames, lavapipe): on is byte for byte the
old on, and off is byte for byte the old off. The change moves rays between places in the shader and nothing else.

**4090 line.** `bounce_light_selection` 0/1 interleaved x2 in one launch: PT trace ms of the meadow and the valley, then
100% crops after Ray Reconstruction and a walking clip.
