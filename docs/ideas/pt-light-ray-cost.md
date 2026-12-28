# Path tracer: light and sky ray cost (22 Dec 2026)

The camera segment and the first bounce are 40 of the meadow's 42 ms of trace on the 4090 (A12, path core
Form A split, one pool: camera 19.6 ms, bounce 1 19.7 ms, bounce 2 3.0 ms, finish 1.0 ms;
docs/ideas/pt-core-occupancy.md "4090 result"). This note asks which rays in those two segments cost the time, what
shipped engines do about the same rays, and which lever to build next.

## Where the time goes

Form B splits a bounce into its extension ray and the rays that light the hit, so its passes give the split the
megakernel hides. Bounce 1, one pool: extend 6.1 ms, shade 4.8 ms, resume 15.0 ms. The resume pass traces the
hit's light rays only: the sky's visibility ray (`rt_sky_visibility()`, one a hit) and the queued sun and light
shadow rays (up to RT_SHADOW_REQ_MAX 3). So the rays that light a hit cost about 2.5 times the ray that found it.

Two things make them dear in the meadow:

- Sun shadow rays run the grass blades' any-hit for back-lit transmittance (`raytracing_any_hit_body_inc.glsl`,
  `transmissive_shadow`), so they cannot end on the first hit.
- The sky's visibility ray (SKY_SHADOW_FLAG) ends on the first hit, but traces with RT_RAY_FLAGS: four-state
  micromaps, so every micro-triangle of unknown opacity still runs the alpha-test any-hit. It runs at every hit,
  and from inside the grass most of these rays are blocked by a blade within a few centimetres.

The bounce ray it stands in for traces with RT_INDIRECT_RAY_FLAGS (two-state micromaps, no any-hit;
docs/ideas/opacity-micromaps.md "Two-state micromaps on indirect rays"). The sky's sample is weighed by MIS against
that bounce finding the sky, so the two estimators of the same light also see slightly different leaves today.

## What is already in (checked against main dbaefc70 and docs/ideas)

| Lever | State | 4090 evidence |
|---|---|---|
| ReSTIR DI (`light_reuse`) | off | A9 M1 meadow: costs time (101.8 -> 107.6 ms at 0.5) |
| ReSTIR GI (`indirect_reuse`) | off | own thread |
| One light ray a bounce point (`bounce_light_selection`, PR 482) | off | A9 M1: no gain |
| SER termination hint | off | A9 M1: no gain |
| Inline shadow rays (+ auto, batched) | off | A9 M1: auto batched much worse |
| Shadow transmittance roulette (PR 551) | off | A9 M1: trace -14 to -16 % at 0.25 |
| Tiny far cull, mesh LOD | off | A9 M1 mesh_lod: noise |
| Light visibility memory, sky light sampling, radiance cache every bounce | on | |
| Two-state micromaps on indirect rays | on | Indiana Jones -55 % main trace |

The flip verdicts for those A9 lines belong to the default-flips work
(fork/pc-results/22dec/judge_A9_M1_meadow.md); this note uses them only to see which ray levers are left.

## What shipped engines do (2025-2026)

- **RE Engine, GDC 2026 (Capcom path tracer):** next-event estimation with streaming RIS; 2-3 shadow rays at the first
  bounce, one at the second and third. The directional light is sampled on its own; punctual and emissive lights share
  one ray; image-based light sometimes joins the RIS set. A 16 x 128 x 128 light grid of bitmasks. No ReSTIR DI (cost).
- **Unreal MegaLights (2025):** one sample a pixel (or four a quarter pixel with stochastic bilinear upsampling),
  screen traces first, a near field of about 150 m then a far-field TLAS, visible light lists per 8 x 8 tile, the
  directional light capped at half the samples. Its hardware ray path skips material evaluation by default and
  trusts the opacity micromaps' classification (Arm, Oct 2026, UE 5.6.1, `EvaluateMaterialMode 0`).
- **Indiana Jones and the Great Circle (NVIDIA, 2025):** four-state micromaps on shadow rays, forced two-state on
  indirect rays; main trace 7.90 -> 3.58 ms on an RTX 5080.
- **D3D12 opacity micromaps (Microsoft, Feb 2026):** `RAY_FLAG_FORCE_OMM_2_STATE` turns a four-state map into a
  one-bit one with no any-hit; suited to effects that need no exact silhouette, soft shadows given as the example.
- **Arm, Moku Central Garden (Oct 2026):** micromaps cut non-opaque triangle hits from 8.6 M to 0.01 M; frame
  +27 % on Mali G2.
- **RTXDI 3.1:** nothing new for sky light; its visibility shortcut is the existing `enableVisibilityShortcut`.

The common thread: shipped path tracers keep the exact alpha test for the sun's shadow (the silhouette you see) and
drop it for rays that feed indirect or soft light. The sky's visibility ray is in the second group: it predicts an
indirect ray and lights a hit with a soft, wide source.

## Lever built: two-state micromaps for the sky's visibility ray

`rendering/pathtracing/opacity_micromap_2state_sky_visibility` (on since 23 Dec, per frame; the 4090 still has to time it). Where
`opacity_micromap_2state_indirect` is in effect, the sky's visibility ray (`rt_sky_visibility()` in the megakernel
and Form A, `rt_wf_sky_visibility()` in the Form B resume pass) traces with RT_INDIRECT_RAY_FLAGS instead of
RT_RAY_FLAGS: unknown micro-triangles take their promoted state (STATE_UNKNOWN_OPAQUE/TRANSPARENT by the alpha at
their centre), and micromapped cut-outs run no any-hit for that ray.

- Switch: RT_MATERIAL_FEATURE_SKY_VISIBILITY_2STATE (4096) in the existing material features word
  (RT_PARAM_MATERIAL_FEATURES). No new binding, rt_param or RT_FLAG bit. A runtime bit, so one launch can A/B it.
- Off is the old ray: without RT_OMM_2STATE_INDIRECT the flags are the RT_RAY_FLAGS constant as before; with it,
  the bit selects RT_RAY_FLAGS when clear.
- Sun and light shadow rays are untouched: their silhouette is the one seen on the ground.
- Image: the sky's sample now agrees with the bounce ray it is weighed against (both two-state). The change is
  where a leaf's edge falls inside a micro-triangle (about 2 texels, `opacity_micromap_scale`), on sky light only.
  Stand-in on lavapipe, which has no micromaps (omm_foliage, custom leaves, sky only, 64 spp): the sky ray's alpha test
  snapped to the centres of 32 x 32 micro-triangles a card: 52.5 dB, mean -0.13%.

Lavapipe has no opacity micromaps, so there the switch changes nothing and the proof is byte-identical images on and
off; the cost and the image change can only be measured on the 4090.

## Lever built: the sky's visibility ray at the end of the hit (23 Dec)

Snag: in the 4090's valley (build 8ff0717f, 1920 x 1080, 81 ms trace) the pass that shades the camera's hits takes
60 ms, and 45.5 with sky light sampling off: about 14 ms for one sample and one ray. The lights' shadow rays had
already moved to the end of the closest hit (`shadow_resolve_at_end`, docs/ideas/inline-shadow-rays.md), but the sky's
ray was still traced in the middle of `shade_local_surface()`, with the surface, its material and the queued light rays
all live across it.

Research: the technique is the same one, live state reduction (NVIDIA, "Path Tracing Optimization in Indiana Jones:
Shader Execution Reordering and Live State Reductions", 2025: spilled bytes in TraceMain 222 to 84, that pass 15%
faster). NVIDIA's ray tracing best practices (2023) give the rule: trace last, keep little across the call. SIGGRAPH
2026's Advances course has nothing newer on it.

Built: `rendering/pathtracing/sky_ray_at_end` (restart, on, needs `shadow_resolve_at_end`). The hit keeps the sky
sample's unshadowed light, origin and direction; once the next ray is picked and the path is packed into the payload,
it traces the sky's ray, then the queued light rays, and adds the light with the factor the queue already uses. As
path_core 2's resume pass does it. Same rays, same weights; the random numbers move only where simulated gas is in the
way.

RADV null device (navi31), landscape_edits scene, switch off -> on, the frame's own flags:

| closest hit | instructions | spilled VGPRs | scratch (B) | stack (B) |
| --- | --- | --- | --- | --- |
| plain surface | 59.9 k -> 54.6 k | 4305 -> 4050 | 33 024 -> 31 744 | 928 -> 640 |
| terrain | 250.5 k -> 246.9 k | 24 151 -> 23 691 | 39 424 -> 37 632 | 912 -> 640 |

The stack is what the hit keeps in memory across its rays: 30% less for both. Raygen, any hit and miss are unchanged.
Lavapipe, landscape_edits, on against off at 1 sample a pixel, undenoised, launches on different frames: means 113.00 and
112.95, and the difference averages out over 8 to 64 pixel blocks as fast as plain noise (0.40 against 0.38 at 32).
Not known until the 4090 runs it: how much of the 14 ms goes, since the ray's own walk (10 km over open ground)
stays.

## The sky's ray by its share of the light (23 Dec 2026)

RTX 4090, a sunlit valley at 1920x1080, path core split: the camera's pass takes 29.9 ms, 21.7 without the sky's light
sample. The first bounce's pass does not move (12.8 against 13.2). Tracing the ray last (above) saved nothing outside
the 2 ms the base drifts by. So what is left is the ray itself, at the camera's hit, and most of those hits stand in
the sun, where the sky is a small part of the light.

What others do:

- Clarberg and Akenine-Moller, *Exploiting Visibility Correlation in Direct Illumination* (EGSR 2008): a guess of the
  visibility as a control variate, the ray only corrects it, unbiased. *Neural Two-Level Monte Carlo Real-Time Rendering*
  (2024) and *Adaptive Multiple Control Variates for Many-Light Rendering* (2025) have the same shape: a cheap estimate
  plus a sampled residual.
- Plain Russian roulette on the ray (0 without it) has the same mean, but where the sky is open, as it mostly is where
  the sun reaches, every skipped ray is an error. With open sky as the guess, only blocked rays are.

Built: `rendering/pathtracing/sky_ray_by_share` (on, followed at run time, needs `sky_ray_at_end`). At the camera's hit,
after the lights' shadow rays:

- share = sky / (sky + the light the point has already), the largest of the three channels; chance q = min(2 share, 1).
- No ray: the sky's light counts in full. A ray: sky (1 - (1 - V) / q). The mean is sky V for any q.
- q is never below the share, so the sum never goes below 0 and the payload's clamp cuts nothing.
- Shade has share 1 and keeps its ray. Bounces keep theirs: the 4090 shows nothing to win there.

The sky's ray now goes after the queued light rays, with the setting on or off, so that whether the sun got through is
known. Feature bit 8192 of the material features word; no new binding or parameter.

Lavapipe, a synthetic gorge at 640x360, 1 sample a pixel, 2 bounces, undenoised, 60 frames each way in one launch:

| Pixels | Mean, on against off | Noise off | Noise on | Rays traced (from the shares) |
| --- | --- | --- | --- | --- |
| Sunlit (44% of the ground) | +0.011% (2 SE 0.017) | 12.1% | 15.8% | about a fifth |
| Shade (41%) | -0.008% (2 SE 0.082) | 66.0% | 66.1% | all |
| All | +0.003% (2 SE 0.018) | 21.5% | 25.0% | about two thirds |

The sunlit ground's noise goes up, to a quarter of what the shade has and the denoiser takes already. The 4090 decides
what it saves and whether the denoised picture shows it.

### Measured on the RTX 4090 (24 Dec, `017e5b68`, valley from above, 1920x1080 for 2560x1440, medians)

| Shot | On | Off |
|---|---|---|
| Whole trace, first pair | 49.95 ms | 51.18 ms |
| Whole trace, second pair | 50.46 ms | 50.79 ms |
| Camera pass of the split trace | 25.93 ms | 27.14 ms |
| Whole trace without sky light sampling | | 44.20 ms |

- It saves 0.8 ms of the whole trace, inside the 2 ms drift the job allows, and 1.2 ms of the camera pass.
- The pictures match: on against off is 44.7 to 45.0 dB, on against on 44.8 dB and off against off 45.0 dB. Fine noise in
  64-pixel tiles is 0.7% higher at the median. No blotches: averaged over 32 pixels, on and off differ by at most 1.3 of
  255, as two shots with it off do. It stays on.
- Sunlit ground comes out about 0.12 of 255 brighter with it on, where two shots alike stay within 0.02. The means before
  the denoiser match, so it likely drops a few of the rare dark samples. It can't be seen.
- 5 to 6 ms of the 6.8 ms sky light sampling costs is left, more than the rays that are left should need. Two likely
  reasons, neither measured: much of this view is in shade, where every point keeps its ray, and pixels traced in one
  group wait for each other, so the group pays for a ray if any of its pixels traces one.
- **Next, looked at and dropped:** a pass of its own for the rays that are left (the wavefront layout: Laine, Karras and
  Aila, "Megakernels Considered Harmful", 2013). This view is mostly shade, where every point keeps its ray, so few would
  go. The path core's wavefront form already moves these rays out of the hit, and was 7 ms slower on the 4090
  (pt-core-occupancy.md). The next section leaves the ray out instead.

## An even sky is left to the bounce ray (24 Dec 2026)

A point the camera sees finds the sky twice: by a direction drawn from the sky's map, with its own ray, and by its bounce
ray, drawn by the surface. Multiple importance sampling shares the light between them. Where the sky is about as bright all
over, the bounce ray is the better of the two (it follows the cosine; the map's draws also go below the horizon), and the
other is one more sample of the same kind.

What others do: Grittmann et al., *Efficiency-Aware Multiple Importance Sampling for Bidirectional Rendering Algorithms*
(SIGGRAPH 2022), and Meyer et al., *MARS: Multi-sample Allocation through Russian roulette and Splitting* (SIGGRAPH Asia
2024), choose how many samples each strategy gets by what it buys for its cost, and give none to one that buys little.
Built for one choice a frame, from the sky alone: per pixel choices would leave pixels traced in one group waiting for each
other, as the share above does.

Built: `rendering/pathtracing/sky_light_sampling_by_need` (on, followed at run time).

- sky_importance.glsl sums, over nine normals (up, four walls, four slopes) and the sky above the horizon, the second
  moment of each strategy for a diffuse surface under an open sky: pi integral(L^2 cos) for the bounce ray,
  integral(L) integral(L cos^2) for the map. Their ratio says how much noisier the map's draws are.
- From 1.5 on, the camera's hits leave the sky to the bounce ray, which then counts it in full. By theory the noise of the
  sky's light goes up by at most sqrt(1 + 1/1.5), 1.29. Below 1.3 they take it back. The limit is set so that a clear
  summer noon, 1.87, is in and a low sun's glow is out.
- Later hits keep the sample: a path's last one has no bounce ray, and the 4090 shows nothing to win there.
- Back-lit, coated, toon, wrap-lit, hair card and subsurface materials keep it as well. Their light samples follow Godot's
  light model, their bounce another one: without the sample a back-lit leaf came out 10% darker, and the red under a
  clear coat 12% darker at a grazing angle.
- What a hit chose travels in the lowest bit of the bounce ray's density. No new binding, parameter or flag. Off with
  `indirect_reuse`, whose reservoirs weigh the camera hit's own sample.

| Sky | Ratio | Sample at the camera's hit |
| --- | --- | --- |
| One colour | 2.76 | left out |
| Clear, sun high, soft glow | 3.25 | left out |
| Overcast, three times brighter overhead | 1.84 | left out |
| Low sun's glow over a dark sky | 1.23 | kept |
| A sky texture with the sun in it | 0.003 | kept |
| The sky bench, July 11:00, clear | 1.87 | left out |
| The same with half the sky in cloud | 1.80 | left out |
| The same, 95% cloud | 1.44 | kept |
| July 19:48, low sun | 1.03 | kept |
| July 20:30, dusk | 0.43 | kept |
| July 01:00, night | 0.0002 | kept |
| December noon, low sun | 1.01 | kept |

Lavapipe, a roofed corner with walls, a blended pane and a back-lit leaf, 320x180, 1 sample a pixel, 2 bounces, undenoised:

| Light | Frames each way | Mean, on against off | Tiles of 20 pixels off by over 3 SE | Noise, median pixel |
| --- | --- | --- | --- | --- |
| Clear sky | 300 | +0.008% (2 SE 0.011) | 0 of 144 | 0.67 to 0.79 |
| Clear sky and sun | 150 | -0.008% (2 SE 0.011) | 1 of 144 | 0.140 to 0.151 |
| Clear sky, with a glowing bar, a metal and a coated box | 500 | -0.009% (2 SE 0.009) | 1 of 144 | 0.77 to 0.89 |

The bound for the saving, on the 4090 in the valley view above: 6.8 ms without any sky sample, later hits' included. That
picture is 43.5 dB from the one with it, where two shots with it are 45.0 dB apart, with 3% less fine noise at the median
tile. Averaged over 32 pixels it differs by at most 2.7 of 255, mostly on a waterfall. Not measured: this setting itself,
and a moving camera.

### Why back-lit leaves keep their sky ray (28 Dec 2026)

Counted on a valley slope at default settings (software Vulkan, 320x180, `BERLENGA_PT_LEAF_COUNT`), per pixel:

| | With plants | Plants hidden |
| --- | --- | --- |
| Light rays from hits | 1.12 | 0.89 |
| Light rays from the haze | 0.45 | 0.33 |
| Sky rays | 0.61 | 0.08 |
| Sky left to the bounce ray | 0.36 | 0.77 |
| Bounces in air | 0.76 | 0.68 |
| Shaded hits | 1.17 | 0.89 |
| Leaf shaders run | 0 | 0 |

The sky rays differ most: a surface with back light never leaves the sky to its bounce. About half of the 0.61 start at
the camera's hits, where the plants-hidden view has none.

Considered: leave them out too, and give the bounce ray that misses the light model's own factor, so the brightness
stays. The light model lets `backlight * (1 / pi - NdotL)` through, over the whole sphere; the bounce ray draws a cosine
behind the leaf. **Not built: the noise is too high.** Calculated for a leaf (albedo 0.3, back light 0.5, no specular)
under an even sky and black ground, standard deviation over the mean of one sample, over tilts from facing up to down:

| | Sky fully open | 40% of the sky open |
| --- | --- | --- |
| Today, both rays | 0.18 to 0.29 | 1.0 to 1.2 |
| Bounce ray as drawn today, with the factor | 1.8 to 5.5, single samples over 1,000 times the mean | not calculated |
| Leaf lobe drawn evenly over the sphere, with the factor | 0.64 to 1.7 | 1.6 to 3.0 |

The mean agrees with today's within 0.3% in each. The rule above accepts at most 1.29 times today's noise. So a leaf's
sky ray is worth its cost; what is left is to make the ray itself cheaper (an inline query instead of a traced ray).

## A sky with a bright spot (28 Dec 2026)

On the 4090 the valley floor's sky counts 1.57 to 1.60 and is left to the bounce. The high view's, under the same clouds, counts
0.032: every camera hit there kept its sky ray, 0.75 to 0.81 M a frame, and no sky sample at all takes 5.9 ms off its trace (28.5 ms that day).

Why, from the same weather drawn on a software renderer (evenness by the sum above, mean over the whole sphere):

| Camera | Ratio | Brightest texel over the mean | Light above 4 times the mean | Its share of the sphere |
| --- | --- | --- | --- | --- |
| Valley floor | 3.99 | 18 | 1.5% | 0.9% |
| High view | 0.17 | 790 | 9.4% | 0.9% |
| 230 m under the high view | 0.92 | 290 | 6.3% | 1.1% |
| High view, no cloud | 5.02 | 21 | 0.0% | 0.003% |

The brightest texel lies within about a degree of the sun: a thin cloud's edge in front of it, scattering its light forward. Squared, that spot
outweighs the rest of the sky, though the rest alone counts 4.7. The ratios differ from the 4090's (another build, the clouds not in quite
the same place), the cause does not depend on that.

What others do: Karlik et al., *MIS Compensation* (SIGGRAPH Asia 2019), take from the light's density what the other strategy already
covers. pbrt-v4 subtracts the mean from its environment map that way.

Built, in the same setting: where the whole sky fails the limit and the sky cut off at 4 times its mean passes it, the camera's hits
draw only what lies above the cut.

- 4 times the mean is where the map's density is 1 / pi, the most a cosine draw has anywhere. Above it the map is the better strategy
  for every surface, below it the bounce ray is.
- The draw still walks the whole map. It is kept with the chance (density - 1 / pi) / density, so what is kept has the density
  `max(density - 1 / pi, 0)`, and the miss shader weighs the bounce ray against that. No second map. The share of hits that trace a
  ray is the spots' share of the sky's light, about one in ten in the high view.
- A sky that is uneven all over (dusk, a dark sky with one lit side) keeps the sample as before.

Lavapipe, a roofed corner with a back-lit leaf, a coated and a metal box, 320x180, 1 sample a pixel, 2 bounces, undenoised:

| Sky | Frames each way | Mean, on against off | Tiles of 20 pixels off by over 3 SE | Noise, median pixel |
| --- | --- | --- | --- | --- |
| Even, with a spot 550 times brighter | 300 | -0.022% (1 SE 0.023) | 0 of 144 | 0.78 to 0.87 |
| The same, the spot 16 times brighter | 250 | -0.006% (1 SE 0.010) | 1 of 144 | 0.43 to 0.48 |
| The same, the spot 20,000 times brighter | 250 | same bytes | | same |

In the last one the spot holds nearly all the light, the rule leaves the sample as it was, and there would be no ray to save.

Not measured yet: the 4090's time, and the picture there after Ray Reconstruction.

## Next levers, in order

1. **Shadow transmittance roulette default** (PR 551, built): A9 M1 -14 to -16 % trace. Its flip is the default-flips
   owner's call on that run's images.
2. **Sun shadow rays past the first bounce in two-state form**: RE Engine and Indiana Jones both spend less on light
   at later vertices; our second-bounce shadow ray keeps the exact test. Measure after this line.
3. **One ray for sun and sky at bounce 1** (RE Engine's merged ray): `bounce_light_selection` does this past bounce 1
   and gained nothing on A9; retry at bounce 1 only if the split shows the sky's ray still dear after this lever.

## The camera segment (23 Dec): measure its parts before building

The camera segment is 17.5 (Form B) to 19.6 ms (Form A) of the meadow's 42 ms trace. That is not the cost of the camera
ray: the pass also shades the first surface and traces its sun and sky rays, exactly the rays this note is about.

**Known.** On 9 Dec the whole first hit cost 11.1 ms (bounce0). Starting the camera ray at a raster depth cost 5.0 ms and
saved nothing, so empty traversal is not the cost (engine-frame-budgets.md, item 1). A raster first hit was sized at about
1 ms at best then. If the first hit really grew from 11 to 17-20 ms, why is not known; the two are different passes.

**What others do.** Indiana Jones starts from the G-buffer (`PrimaryHitDescFromGbuffer`), as does RE Engine (GDC 2026), with
2 or 3 shadow rays at the first bounce. Capcom found reordering not worth it yet. NVIDIA's Indiana Jones post gives
reordering 4.07 -> 3.08 ms, but its first segment is already a bounce, so it says nothing about reordering camera hits.
No source found gives a cost for reordering camera rays in foliage.
- https://docswell.com/s/CAPCOM_RandD/5DM2NL-gdc2026-implementing-real-time-path-tracing-in-re-engine
- https://developer.nvidia.com/blog/path-tracing-optimization-in-indiana-jones-shader-execution-reordering-and-live-state-reductions/

**Candidates**, each decided by one shot of pc-jobs/next-batch-camera-split.md:
1. No reorder on camera hits only, if ser_off is no slower on the camera pass. A small switch.
2. Two-state sky ray at the first hit: already PR 674.
3. Fewer or cheaper sun rays at the first hit, if sun_off shows the sun ray dominates.
4. Raster first-hit material (Form B of item 1), only if none of the above explains the time. Large, and changes the look.

## The megakernel's pt_state (448 MiB against a 0.2 GB budget)

A12 PW_pool, RD memory list at the end of the run (pt_state 584.3 MB = the path queue's 136.6 MB + 447.7):

| Buffer | MB | What it is |
|---|---|---|
| RT Geometry Buffer | 216.0 | one 176-byte RT_GeometryData row per traced entry and surface, grown by 1.5x (at least 0.86 M rows used) |
| RT grass rest records | 146.3 | 708 grass tiles' rest-pose records, 68 bytes a copy |
| RT Material UBO Pool | 48.8 | material constants |
| RT Radiance Cache | 16.0 | the radiance cache |
| other RT buffers | ~20 | lights, motion, reservoirs off |

Proposed fix:

1. **Count the grass rest records as geometry.** They are per-blade rest geometry, the same kind as the
   "RT vertex capture arena" that already counts as rt_geometry. The category rule in
   `RenderingDevice` (name prefix list) misses "RT grass rest". Moving them leaves pt_state at about 301 MB and puts
   146 MB in the geometry budget. Catch: in that run rt_geometry was 938 MB, so the move takes it to 1084 MB, past
   its 1.0 GB budget (tools/vram_gate.py). The true picture is a geometry overrun, not a path state one; the
   rest-pose records' own lever is in docs/ideas/vram-budget.md ("Rest-pose plants traced as instances").
2. **Share geometry rows between the instances of one surface.** The CPU record path for MultiMesh instances
   (`render_raytracing.cpp`, the per-instance loop that sets `instance_data_address = address + mi * stride`) pushes a
   full 176-byte row per instance, identical but for that address. The GPU-records path already shares one row per
   (facing, LOD level) and finds the instance from the TLAS entry. Shipped tracers do the same split (RTXPT: geometry
   data per mesh, a small per-instance record). Fix: give the CPU path the GPU path's shared rows, so a MultiMesh
   surface costs a few rows instead of one per instance. If most of the 0.86 M or more rows come from that loop, this
   saves up to about 200 MB and brings pt_state under 0.2 GB with the radiance cache and material pool unchanged.
3. Before building step 2, count the rows by path on the next meadow run (which loop pushed them), so the saving is
   measured rather than assumed.

### Built (22 Dec, one PR, all three)

- **Rest records are geometry.** "RT grass rest records" now count as rt_geometry (`RenderingDevice` prefix list).
- **Written straight into their tiles.** The rest record pass wrote into the shared capture arena, then a copy moved
  each tile's records into its own buffer. The pass now writes into the tile's `next_records` buffer (the capture
  request's `output`), so the arena no longer has to hold every tile's records for a frame, and a tile that has not
  been recorded for `RT_REST_TILE_KEEP_FRAMES` frees its spare buffer (half of each tile's double buffer sat idle).
  Same bytes in the same buffers as before.
- **Shared cage rows.** A row census (`BERLENGA_TLAS_CPU_STATS`, new `RT_TLAS_ROWS` lines) on the lavapipe grass bench
  found the per-copy rows were not the CPU MultiMesh loop (every copy there took the GPU record path) but tet cage
  entries: 187,563 of 190,057 rows were `RT_GEOM_FLAG_CAGE_RECORD` rows, one full set of every cage tet per grass
  MultiMesh tile, identical but for the tile's record address (17,885 distinct rows). The shared entries are now keyed
  by the cage and every word the copy gives the row (material, layers, facing, record layout), not by the tile, and
  hold no record address: each cage job names its tile's record buffer (`CageJob::mm_source`), the cage pass writes
  it beside the record in the cage record table, and `raytracing_custom_fragment_inc.glsl` reads it from there
  (`rt_cage_records.w`). Lavapipe grass: 190,057 rows to 21,846. The record table grows by 4 bytes per cage record.
- **What it saves** (lavapipe grass, frame 120, cages at full detail, image byte-identical):

  | MB | Before | After | |
  |---|---|---|---|
  | RT Geometry Buffer | 25.5 | 3.4 | shared cage rows |
  | RT cage record table | 5.2 | 10.4 | the source slot per record |
  | RT grass rest records | 51.2 | 51.2 | moved from pt_state to rt_geometry; no tile was idle |
  | RT vertex capture arena | 86.6 | 86.6 | other captures set its size here |
  | pt_state | 151.4 | 77.6 | 51.2 of the 73.8 is the move, 22.1 the rows |
  | rt_geometry | 661.2 | 717.6 | the move and the table |

  So the real saving there is about 17 MB; the rest is accounting. Writing into the tiles directly saved nothing in
  this scene. On the meadow the move alone would take rt_geometry from 938 to about 1084 MB, past its 1 GB bar, unless
  the arena shrinks there: not shown yet.
- The meadow check is `pc-jobs/next-batch-meadow-memory.md`: rt_geometry against its 1 GB bar on the 4090, and the
  meadow's own row census.

## The haze's rays by their share (24 Dec 2026)

WeatherMap3D's haze (`traced_haze`, on) lights every stretch of every path at one point, with a shadow ray to the sun. In
a grass meadow under a clear sky that is most of the light rays: 14,525 of 23,014 a frame at 160x90, against 8,489 from all
the surfaces met. Near the eye the haze scatters about a thousandth of the light, so most of those rays decide nothing.

What others do: fog in Unreal's MegaLights and in most games is lit on a coarse grid (froxels), which is what the traced
haze replaced for its sharp shafts. NVIDIA's RTX Volumetrics (2025) resamples the light with ReSTIR; the pages found give
no ray counts. No source found leaves such rays out, so this is the sky ray's method above (Clarberg and Akenine-Moller
2008) at a point in the air.

Built: `rendering/pathtracing/haze_ray_by_share` (on, followed at run time), in `rt_volume_direct()`. share = the haze's
unblocked light over it and what the path holds already; chance min(2 share, 1); without the ray the light counts in
full, with it what is blocked comes off over the chance. Where the path itself scatters in the haze, what lies beyond is
not counted as held. Paths that train the radiance cache, ORCA's first pass and ReSTIR PT keep every ray.

- The same meadow: 6,816 sent, 7,718 left out (53%). It has 6,036 pixels of open sky, which keep theirs, so of the
  rays on the way to a surface about nine in ten are gone. `BERLENGA_PT_LEAF_COUNT` prints `RT_HAZE_RAY_COUNT`.
- `docs/bench/haze_ray` (a slatted roof, deep shade, sunlit ground, sky; lavapipe, 192 frames of 4 samples): the mean is
  0.0019% off (2 standard errors 0.015), each quarter of the pixels by brightness within its error, noise the same
  (30.6% a frame both ways). Haze 30 times thicker: 0.0006% (0.0063), noise 9.0 and 9.1%.
- Not timed on a graphics card.
- Tried and left out: folding the lamps' code out of `rt_volume_direct()` in scenes without lamps. Fewer instructions
  (27,226 to 25,876), but 250 registers instead of 187 on RADV.
- The open sky's rays: next section.

## Above everything: the haze's rays that can't hit (28 Dec 2026)

On the RTX 4090 the sun's light in the haze costs 1.75 ms of the bamboo meadow's 9.4 ms trace (28 Dec, 1920x1080, haze lit
against not, in turn). After the share above, most rays left belong to the open sky: they are lit up to 1.5 km away, so nearly all start
hundreds of metres above the last bamboo. They can only find the sun.

What others do:

- [Real-Time Volumetric Shadows using 1D Min-Max Mipmaps](https://dspace.mit.edu/entities/publication/bce6beb1-7e68-47b1-a90a-0742fe0bca26)
  (Chen, Baran, Durand and Jarosz 2011) lights fog with the smallest and largest depth of whole pieces of a shadow map: a
  stretch on the light's side of every occluder there is lit without a test of its own. This is that bound, without the
  shadow map: the highest occluder a cell, from the objects' boxes.
- [Smolder](https://advances.realtimerendering.com/s2026/content/AlexanderMueller_Smolder_Siggraph26.pdf) (007 First Light,
  SIGGRAPH 2026) keeps a very coarse shadow map of the whole 4 km level beside the cascades, and drops the lights that reach no
  volume before any ray marching. It says nothing about sun rays that cannot hit.
- Chance (the share above) would be noise here: the sky behind is clean, and these rays carry up to a fifth of the pixel's light.

Built: `rendering/pathtracing/sun_clearance_map` (on, followed at run time), `RTSunClearance`. A 128 by 128 height map, slid
along the sun's direction: a point and everything between it and the sun share one cell, which holds the highest top of any
shadow caster's box there. Above it the ray is left out; simulated gas is still asked. Boxes grow
by the sun's angular width, by 2 m on every side for what sways past its bounds, and by a material's declared `vertex_motion_bound`; outside the
map the highest top of the scene decides. Every directional light can use that highest top, the map is the first one's.
The processor makes it from the instances' boxes while it checks them for the acceleration structure anyway, and it is sent only when it changes.

- `docs/bench/haze_ray --share=off`, map on against off: 33,279 of 146,391 haze rays gone, all pixels the same to the bit.
- Unit test: 600,000 points under five sun heights and three sun sizes, none called clear that a box grown by 2 m shades.
- The real meadow at default settings (160x90, lavapipe, sun 12 degrees high): 5,007 rays above everything, 13,189 left out by
  share, 3,089 sent, where 7,971 were sent before. All light rays together fall from 23,789 to 18,539. Of the points in front of
  the open sky 95.2% are above their cell, against 96.9% that no box shades and 81% above the highest thing of the scene;
  256 by 256 cells would reach 95.6%.
- By share, map on against off (64 frames of 4 samples): the mean 0.0011% apart (2 standard errors 0.026), noise the same.
- Making the map from the meadow's 26,518 boxes takes 0.12 ms on a slow cloud core; nine in ten repeat the box before.
- Not timed on a graphics card yet: `pc-jobs/haze-clear-28dec`. Expected 0.3 to 1.2 ms of the 1.75, as nothing yet tells the ray's part
  from the light's own.
- One object without real bounds fills the map and every ray stays. LeafFall3D's and SeedDown3D's copies claimed a box 20 km high,
  so leaves in the wind would have done that: they now carry the box of what they draw, to the metre. `PERF_FEATURES` prints
  `rt_sun_clearance_percent`, the share of the air within the haze's reach that the map calls clear.
- Joined with main of 28 Dec: two launches of docs/bench/haze_ray no longer repeat to the bit, with the map off in both. Some frames
  differ by the last digit of a half float all over the picture, cause not known. With the map on against off, 30 of 64 frames are the
  same to the bit, each with about 67,000 rays left out; the others differ by that last digit.
