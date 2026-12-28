# Thin casters: grass blades that rays meet without a shader (23 Dec 2026)

Setting `rendering/pathtracing/thin_shadow_ray_share` (0.25; 0 at start-up turns it off), shader
`render_mode rt_thin_caster`.

## Problem

A grass blade has no cut-out, but it lets a little light through (`BACKLIGHT`; about 5 % in green). Since opaque shadow
traversal (docs/ideas/inline-shadow-rays.md) a surface that lets any light through loses the opaque geometry flag, so
that shadow rays can filter through it. In a meadow that is nearly every surface, and it costs twice:

- **Every other ray pays too.** Camera, bounce and sky rays launch the any-hit for each blade they cross on their way,
  only for it to accept the blade at once. An any-hit call stops the hardware's traversal each time.
- **Each shadow ray runs the blade's whole `fragment()`**, mud, frost, snow and wetness included, about 1.25 times
  (docs/ideas/shadow-transmittance-roulette.md), to learn that about 95 % of the light stops there.

On the RTX 4090 (build A12, one dispatch a bounce) the rays that light the first bounce's hits took 15.0 of that
bounce's 26 ms, against 6.1 for the ray that found them (docs/ideas/pt-light-ray-cost.md).

## What the field does (latest first)

- **NVIDIA's forest demo** (vk_forest_ray_tracing, Nov 2026, `shadowRayVisible()` in raytrace_beauty_gi.rgen.glsl):
  shadow rays trace with `TerminateOnFirstHit | Opaque`. No any-hit runs, and no light passes through a leaf on its way
  to another surface; a leaf's own back light is shaded where it is hit. 2560x1440 traced, over 60 fps on a 4090.
- **NVIDIA, "Real-Time Path Tracing in Games: Best Practices" (June 2026)** and "Best Practices for Using NVIDIA RTX Ray
  Tracing" (2023): flag geometry opaque wherever possible, an any-hit interrupts the hardware's search and may run many
  times a ray.
- **Indiana Jones and the Great Circle** (NVIDIA, 2025): any-hits were 17 % of the main trace's samples before opacity
  micromaps.
- **Sun et al. 2025**, "Stochastic Ray Tracing of Transparent 3D Gaussians"; **Enderton et al. 2010**, "Stochastic
  Transparency": coverage as a coin flip, unbiased in expectation. **Arvo and Kirk 1990**: Russian roulette.

The demo drops the light through leaves. That would be a visible loss here (a meadow's shade is green), so the light
stays and is sampled instead.

## Design

The light that reaches a point is V = S + T: S when no thin caster is on the way, T what filters through some.
S needs no shader. T is small, and only T needs one.

- Thin casters carry the **opaque geometry flag**. All rays meet them in hardware.
- A light's shadow ray draws once. With probability `1 - share` it traces as usual and stops at the first blade: it
  returns S. With probability `share` it traces with `NoOpaque`, filters through blades as before, and divides what
  it finds past at least one of them by the share: it returns S + T / share. The mean is S + T. No extra ray.
- **Which surfaces.** Custom shaders say so (`rt_thin_caster`: the meadow's and crops' blades, PlantGenerator's herbs,
  TreeGenerator's leaves while they pass at most 0.25 of the light; see "Tree leaves").
  A BaseMaterial3D is one when its back light times its albedo colour is at most 0.25 and it has no backlight texture.
  Never one with alpha scissor, blending, fade, transmission or a medium: glass, curtains and lamp shades filter every
  ray as before.
- **Flags.** On an opaque surface the blend class field is unused (0), so class 6 marks a thin caster. A bit of the
  shadow ray's own payload says that the ray passed one. rt_param 124 is the share.
- The draw hashes the ray and the path's random state without advancing it, so a traced ray and its inline query
  decide alike and nothing else in the frame's random sequence moves.
- **A clear-segment test** (ReSTIR's reconnection) takes thin casters as solid (`rt_shadow_clear_only`): the weighted
  light of a filtered ray could otherwise read as a clear segment.
- Forward+'s ray-traced volumetric fog queries use `NoOpaque` already and filter every ray, unweighted.

A filtered ray runs the any-hit for a plain opaque surface too, once, which ends it.

## Checked

docs/bench/shadow_rays `--scene=forest --custom --solid-blade`, 240x136 on lavapipe, `--thin=0.25` against the full filtering.
Its cards let 25 to 60 % of the light through, far more than grass, so the noise here is an upper bound.
- 64 samples: mean brightness 0.01 % apart; 8x8 pixel blocks 0.35 % apart (RMS).
- 1 sample, against the 64 sample picture: RMS error 0.1792 instead of 0.1778.
- Traced and inline shadow rays give the same picture to the bit.
- Frame time there (480x270, 16 samples, one launch each on a busy machine, so only a hint): 5.1 s instead of 7.5 s.

Open until the 4090: the time in the meadow, and the picture after Ray Reconstruction with the share at 0.25 and at 0
(pc-jobs/next-batch-traced-plants.md).

## Filtering rays in groups of their own (24 Dec 2026)

The choice above was drawn for each ray. A GPU runs 32 threads together, and a group goes on when its slowest thread is
done. At a share of 0.25 a group of 32 hits holds no filtering ray with a chance of 0.75^32, one in ten thousand: nearly
every group waits for a ray that runs a shader at each blade it crosses, and three in four rays get nothing for having
none to run.

On the RTX 4090 (meadow, build 9325ef9d, 24 Dec) all the frame's rays traced alone, with every surface solid, take 4.5
to 5.2 ms, about 1.3 of them the sun's. The sun's share of the 22 to 26 ms trace was about 9 ms at the last split
(build A30, less what thin casters saved since). The same build at three shares (24 Dec):

| share of the rays that filter | 0.05 | 0.25 | 1 |
|---|---|---|---|
| trace, ms | 19.7 | 22.5 | 25.9 |

If the cost followed the number of filtering rays, 0.25 would cost a quarter of what 1 does over none. The three shots
bend instead: 2.8 ms for the first 20 points, 3.4 for the last 75. A group of threads waits for its slowest ray, and at
a share of 5 % a group of 32 already holds a filtering ray four times in five. So how much filtering costs in all is
open. `T(s) = a + b (1 - (1 - s)^n) + c s`, n the rays that wait together, runs through all three shots for any n:

| n | nothing filters | 0.1 | 0.5 |
|---|---|---|---|
| 4 | 18.7 ms | 20.6 | 24.4 |
| 16 | 16.9 ms | 21.1 | 23.7 |
| 32 | 11.3 ms | 21.5 | 23.7 |

Shots at 0.1 and 0.5 tell small groups from whole ones. Below 0.05 the setting is held at 0.05, unless
`BERLENGA_PT_THIN_SHARE_MIN` (environment, read at startup, a measuring aid) says less.

**Technique: a coherence hint for shader execution reordering.** The random choice is made before the reorder and goes
into the hint, so that hits whose shadow rays filter share groups:

- **Khronos, VK_EXT_ray_tracing_invocation_reorder** (Nov 2025) and **HLSL proposal 0027** (Shader Model 6.9, 2026): the
  hint is for what the shader is about to do that its identity does not say; it ranks below the hit's shader, and should
  use few bits.
- **Werness, NVIDIA, Vulkanised 2025** and **NVIDIA's SER whitepaper**: a roulette decision belongs in the hint. A wrong
  hint costs time only, never the picture.
- **Indiana Jones and the Great Circle** (NVIDIA, 2025) passes whether the path ends in the same way.

Choosing by blocks of pixels would also make groups alike, but neighbours would then share their noise, which a denoiser
takes for detail. With the hint each pixel still draws alone.

Design (`rendering/pathtracing/ser_thin_shadow_hint`, on, read every frame):

- One draw for all the shadow rays of a hit, `rt_thin_shadow_vertex_filters()`: a hash of the random state in the
  payload, which it does not advance. The ray generation shader reads the same payload after the trace and before
  `reorderThreadEXT()`, so both decide alike. The mean stays exact: each ray still filters with the same chance.
- The hint's bits, least first: light through the surface, hair, filters, ends in the radiance cache. A path that will
  end traces no shadow ray and leaves the third bit at 0.
- The bit exists only while a material that is a thin caster does, so that other scenes sort by the bits they had.
- Switching the setting changes the order of the threads and nothing else: the picture is the same.
- Rays that the ray generation shader casts itself (haze, ReSTIR's reconnections) draw for themselves as before (with light
  by material, below, they walk as the others do).

Checked on lavapipe, which does not reorder, so this proves the picture and not the time: the forest bench above at a
share of 0.25, one draw a hit against one a ray.
- 64 samples, against 128 with every ray filtering: mean brightness +0.36 % and +0.37 %, RMS error 5.21 and 5.26 of 255,
  8x8 pixel blocks 0.86 and 0.87.
- 1 sample: the same mean and the same error to 0.02 %.

Open: the 4090's time with the setting on and off.

## Fewer filtering rays after a bounce (24 Dec 2026)

Measured on the RTX 4090 with `path_core` 2, which times a path's parts apart (meadow, build 9325ef9d, 24 Dec), at two
shares of the rays that filter:

| ms | 0.25 | 0.05 |
|---|---|---|
| camera hits, their light rays included | 10.7 | 9.3 |
| light rays of both bounces | 7.9 | 6.1 |

So 1.8 ms go to filtering after a bounce. A bounce point's light reaches the pixel through the surface it bounced off,
which passes on only part of it, yet its rays filtered as often as those of what the camera sees.

**Technique: roulette by contribution.** For a given number of rays the noise is least when each is kept in proportion
to what it can bring the pixel.

- **Rath et al., "EARS: Efficiency-Aware Russian Roulette and Splitting"** (SIGGRAPH 2022): the best survival is the
  root of the second moment over the cost. **Meyer et al., "MARS"** (SIGGRAPH Asia 2024) extends it to several sampling
  techniques, and **"NRRS: Neural Russian Roulette and Splitting"** (2025) learns it. All need estimates of the light,
  which a frame of one sample does not have. What the path still carries is the part known exactly.

Design (`rendering/pathtracing/thin_shadow_share_by_throughput`, on, read every frame):

- The share at a hit is `thin_shadow_ray_share` times the path's throughput (its largest channel, at most 1), but no
  less than a fifth of the setting. The light found is divided by that share, so the mean is exact. One ray brings the
  pixel no more than a camera hit's could: no new bright dots.
- Paths whose light is stored without their throughput keep the full share, as it counts in full there: those that train
  the radiance cache or fill ORCA's map, and every path with ReSTIR PT.
- What the camera sees through its first hit is as before. A share of 1 stays 1.
- The ray generation shader's hint (above) draws with the same share.

Checked on lavapipe, the forest bench with 3 bounces, 64 samples, against 256 with every ray filtering:

| | mean | RMS error, of 255 | 8x8 pixel blocks |
|---|---|---|---|
| off (0.25 everywhere) | +0.89 % | 5.80 | 1.38 |
| on | +0.89 % | 5.82 | 1.38 |
| 0.05 everywhere | +0.85 % | 6.80 | 1.44 |

Open: the 4090's time with the setting on and off, 1.8 ms at most.

## One roulette, not two (24 Dec 2026)

Counted in the valley (slope view, 15,325 herbs and 531,285 blades within 250 m, three points a path, one sun and one sky
ray at each): 28 % of the light rays from camera hits meet a leaf or a blade, 47 % after one bounce, 60 % after two. A
filtering ray runs 0.3 to 0.7 any-hits. At a share of 0.25 that is 0.27 any-hits a pixel, too few to cost much by
themselves. But 7 to 15 % of the light rays run one, so a group of 32 rarely goes without. What there is to gain is fewer
filtering rays. Trees were not in the count: their calls come on top.

A ray that filters has played roulette once, at the share s, and its light is divided by s. Behind the first leaf, which
lets T of the light through, it plays again at `shadow_transmittance_roulette` (r = 0.25): it goes on with chance T / r
and carries r. So light through one leaf arrives as r / s with chance s T / r. At s = r = 0.25 that is **1 with chance T**.

**Technique: one threshold for both.** Behind a thin caster the threshold is the share itself. Then the light arrives as
s / s = 1 with chance s T / s = T, whatever s is, as long as T is at most s. Further leaves multiply the same way. The
light found has the same mean and the same spread at 0.1 as at 0.25, from 2.5 times fewer filtering rays. Fewer rays with
the old threshold paid for it in noise (0.05 everywhere, above): the second roulette left each ray that got through worth
r / s = 5.

- **Vorba and Křivánek, "Adjoint-Driven Russian Roulette and Splitting"** (SIGGRAPH 2016) and **Rath et al., "EARS"**
  (SIGGRAPH 2022): roulette should bring every path that survives to the same contribution to the pixel, its weight
  window. Two roulettes in a row with different targets undo each other. Here the target is the light an open path brings.

Design:

- The shadow ray carries its share in the payload's `hit_t`, which a shadow ray did not use, to its any-hits. The inline
  query has it at hand, and hands it to the shadow callables in 16 spare bits of their flags. Both compare against the
  same 16 bit value.
- Only a ray that has passed a thin caster uses it (`SHADOW_THIN_PASSED_FLAG`, set before the leaf's own test). Glass and
  blended casters alone keep 0.25, and a roulette of 0 stays off.
- `thin_shadow_ray_share` is 0.1 by default, was 0.25. Grass lets 0.02 to 0.07 through (its albedo squared times 0.7),
  PlantGenerator's leaves 0.04 to 0.15. A BaseMaterial3D can be a thin caster up to 0.25: its light gets noisier.
- After a bounce the share falls with what the path carries, to a fifth, but not below 0.05: under T a ray that gets
  through is worth more than 1 again.

A filtering ray goes on past its first leaf more often than before (T / 0.1 against T / 0.25), so the any-hits after the
first stay as many. The first ones, and the rays that filter, fall to 40 %.

Checked on a processor with the crossings of the valley slope's real light rays (46,000 pixels' paths, three points each;
only rays that meet a leaf and nothing solid). RMS noise of one ray's light, by what a leaf lets through:

| share, threshold | T 0.04 | T 0.08 | T 0.15 | any-hits a ray (T 0.08) |
|---|---|---|---|---|
| 1, 0.25 | 0.065 | 0.084 | 0.094 | 1.17 |
| 0.25, 0.25 (before) | 0.141 | 0.195 | 0.264 | 0.29 |
| 0.1, 0.25 | 0.223 | 0.317 | 0.437 | 0.12 |
| **0.1, 0.1** | **0.139** | **0.195** | **0.326** | **0.14** |
| 0.05, 0.05 | 0.140 | 0.248 | 0.469 | 0.08 |

The mean is within 0.3 % of the exact light in the new row.

In the engine (lavapipe, the forest bench above, 240x136, 3 bounces, 64 samples, against 512 with every ray filtering).
Its cards let up to 0.17 through, more than grass:

| | mean | RMS error, of 255 | 8x8 pixel blocks |
|---|---|---|---|
| 0.25 before | 114.312 | 7.17 | 3.50 |
| 0.25 now | 114.307 | 7.16 | 3.49 |
| 0.1 before | 114.305 | 7.59 | 3.51 |
| **0.1 now** | **114.316** | **7.24** | **3.50** |
| no radiance cache, every ray filters | 114.850 | 7.37 | 3.30 |
| no radiance cache, 0.25 before | 114.829 | 7.57 | 3.28 |
| no radiance cache, **0.1 now** | 114.839 | 7.65 | 3.30 |
| and 8 more lamps, 0.25 before | 115.098 | 7.60 | 3.32 |
| and 8 more lamps, **0.1 now** | 115.102 | 7.67 | 3.33 |

- Every row's mean is 2.6 to 2.8 % over the 512 sample picture's, with every ray filtering or not: the number of samples
  does that, not the share.
- Traced and inline shadow rays give the same picture to the bit.
- Against 64 samples with every ray filtering (same random numbers): ORCA's cache a frame, mean -0.01 % before and now, RMS
  1.90 before, 2.24 now. ReSTIR PT, mean 0.00 % before and now, RMS 2.00 before, 2.39 now.

Open: the 4090's time and the picture after Ray Reconstruction (pc-jobs/next-batch-thin-share.md).

## Tree leaves (24 Dec)

TreeGenerator's leaves were left out by mistake. Their material starts as a BaseMaterial3D and becomes a custom shader
(`_flutter_material()`), which does not carry the BaseMaterial3D rule over, so every sun ray that met a leaf ran its
fragment(). Counted in the bamboo meadow by following each path through the frame's own structure
(BERLENGA_PT_RAY_COST's rays, with the real material classes and surface sides): 0.19 leaf shaders a sun ray from the
camera's hit and 0.29 to 0.33 after a bounce, about half of them in tree leaves, although grass covers most of the view.

- `_leaves_are_thin_casters()` applies the same bound, 0.25: the leaf colour, or the season's turned colour with the light
  a dead leaf passes, times the material's tint and backlight. Dark green leaves pass 0.05 to 0.2. Pale broad leaves (beech 0.30)
  and bright autumn crowns (aspen, wild cherry) pass more and filter every ray as before, as do cut-out leaf cards and leaves
  with a backlight texture.
  With `thin_shadow_light_by_material` on (since 28 Dec 2026) pale leaves are thin casters as well: the share of rays that go
  on is never below the light the leaf passes, so the noise this bound was for does not arise.
- Pictures, a back-lit crown filling the frame (docs/bench/trees, sun at 30 degrees behind it, 192x108 on lavapipe, share
  0.25; error of a 4 sample picture against 96 samples a pixel over five frames, of 255). The mean holds and the raw
  noise rises by 8 %, inside the bound as past it, so what Ray Reconstruction makes of such a crown is still to be judged:

  | leaf | light through | mean before / after | error before / after |
  |---|---|---|---|
  | oak, the palest found inside the bound | 0.249 | 0.1594 / 0.1593 | 19.7 / 21.2 |
  | beech, forced past it | 0.298 | 0.1808 / 0.1807 | 20.3 / 22.0 (23.1 at a share of 0.1) |

  A chance to filter that follows each material's own light would add less; it needs the ray to know the leaf first.
- Leaves that burn discard, so the engine takes them as cut out and not as thin while the fire's code is in the shader.
- Counted again with the change, structure built at 1920x1080: the shadow rays that do not filter run 0.000 leaf shaders
  from the camera's hit instead of 0.118. After a bounce, at a share of 0.1, 59 % of 8x4 pixel groups hold a ray that runs
  one; with the trees left as they were it is 76 to 81 %.
- The meadow's three 4090 times at shares of 0.05, 0.25 and 1 (19.69, 22.5, 25.92 ms) lie on a line over the counted share
  of 4x2 pixel groups in which a sun ray runs a leaf shader, within 0.03 ms: 14.0 ms + 7.1 ms a unit. That is three points
  and the best of four measures tried, so it is a prediction to test: 22.5 ms becomes 20.9 with this change, and 17.5 with
  a share of 0.1 as well.

## Light through a leaf from its material (24 Dec 2026)

With one roulette and tree leaves in, about 3 light rays in 100 still run a leaf's shader, and the count above says small
groups wait for them: 17.5 ms against 14.0 with none at all. That is the most there is to gain, if the count is right.

**Why not only draw later.** The first plan let the ray stop at a leaf, drew there with that material's own chance, and
sent the rays that go on through the leaves' shaders. Its answer is exact, but the smallest useful chance is the light the
leaf passes (0.04 for grass, 0.05 to 0.25 for tree leaves), so about 3 rays in 100 would still run a shader, as now.
Only light known without the shader removes it.

**Technique: stochastic transparency with the alpha as material data.** Enderton et al. (2010) stop a ray at a
transparent surface with the chance of its alpha. Here the alpha comes from the hit's material, not from an any-hit.

- NVIDIA's RTX Mega Geometry forest (HPG 2026) runs no any-hit and passes no light through leaves; it names that as future
  work. Assassin's Creed Shadows (SIGGRAPH 2025) scales fully opaque leaves by their mean cover for its cheapest rays. This
  is between the two: a mean per material, but each leaf on the way still counts. No shipped path tracer that does
  the same was found (searched 24 Dec).

Design (`rendering/pathtracing/thin_shadow_light_by_material`, on, read every frame; `lights_trace_thin_walk()`):

1. Every ray traces with thin casters opaque and ends at the first thing found, as most do now. Nothing: lit. Solid: dark.
2. A thin caster whose material tells its light T: the ray goes on with chance T, or `thin_shadow_ray_share`
   (0.1) if that is more, else dark. This ends nearly all of them. A ray that goes on is worth T over its chance.
   A higher chance makes such rays more even and costs traces, not shaders. Whether one in ten is worth it over T alone
   (half a percent for grass) is a question for the 4090.
3. Those left walk from the origin through the opaque casters, nearest first: solid ends them, a leaf multiplies its T in,
   and the ray stays with the chance that keeps its worth.
4. Past the last leaf, one trace with only the non-opaque casters (glass, cut-outs, blended surfaces) finds their part.

The mean is the product of the T, whichever leaf step 1 found, because step 3 starts over and divides by step 2's chance.
Without a T, `thin_shadow_ray_share` of the rays that reach the caster trace again with the shaders.

- T lives in `RT_MaterialData::thin_light` (a spare word, 10 bits a colour, square roots so that a dark blade keeps its
  half a percent), so no blend class is needed for brighter leaves; class 7, the last one, stays free.
- A BaseMaterial3D without an albedo texture tells T by its colours. A shader does by the material parameter
  `rt_thin_caster_light`: GrassField3D averages the squared colour over a blade and over its fresh, dry and dead
  blades, TreeGenerator the leaf's colour with the season's share turned, times the back light. The shader must declare
  the uniform: a material that is copied, cached or saved keeps only declared ones, and the meadow's trees lost theirs so.
- Where stem, leaf and petal share a surface (PlantGenerator), one value a material is wrong for all of them. The colour in
  the mesh tells them apart: a vec4 with w = 1 is multiplied by the hit triangle's mean vertex colour, read from the
  triangle the shadow ray stopped at. Vertex alpha is the plants' browning, and a yellowing leaf passes up to four times
  the red of a green one, so two more values (`..._worn`, at alpha 0.65, and `..._dead`, at 0) are mixed in by it.
  On cluster structures the triangle is known only with NVIDIA's reordering extension; elsewhere the shader answers.
- The traced rays draw at the leaf, so there is nothing to sort by before the hit: `ser_thin_shadow_hint` does nothing for them.
  Since 28 Dec 2026 inline shadow rays take the light from the material too (docs/ideas/inline-shadow-rays.md, "Leaves whose
  light the material tells").
- The single ray of the setting off (and of the sky) is a mode of the same loop, so that a shader holds one shadow trace and
  not two. RADV, offline, the meadow's flags (instructions before the setting / with a trace each / with one):
  a material's closest hit 74,908 / 77,503 / 64,241; the ray generation shader 27,090 / 46,450 / 32,369, of which its own code
  9,549 / 10,296 / 9,648: the rest is that compiler's copy of the traversal at every trace.
- What is lost: differences inside a material, in the passed light only. The leaf's own look is untouched.

Reach, counted in the bamboo meadow at default settings (160x90, `--bamboo-shot --weather --wind=7,0 --day=200`,
`BERLENGA_PT_LEAF_COUNT=4`):

| | materials that tell their light | leaf shaders run a light ray |
|---|---|---|
| first form | 3 of 179 thin casters (grass only) | 0.038 |
| copied materials keep the value, plants by vertex colour | 176 of 176 | 0.021, all from the ray generation shader's own rays |
| those rays (haze) take the same way | 159 of 159 | 0 of 564,151 rays |

(The first two rows with `bounce_hit_groups`, `diffuse_hit_groups` and `cheap_camera_hits` off, for a faster start; the last with
nothing changed. The number of materials traced differs from launch to launch as the scene fills in.) Two materials still ask their
shaders, 264 times in those rays: hit group 14, not marked thin casters (which
surface they are on is still open). `PERF_FEATURES` prints
`rt_leaf_materials`, `rt_thin_casters` and `rt_thin_light_known`, and `tools/perf_reach.json` holds the least they must show.

Checked on lavapipe (no 4090 times yet):

- Quads over white ground, 40 frames of 17 samples, light under each against `thin_shadow_ray_share` 1 (exact, green
  channel): one thin caster 0.0417 against 0.0420, two stacked 0.0018 and 0.0018, glass over or under one 0.0137 and 0.0136
  against 0.0135 and 0.0139, a solid under one 0. All within the noise. Standard deviation of a pixel at a share of 0.1:
  0.030 against 0.048 with the shaders, and behind glass 0.010 against 0.029.
- An oak's crown against a sun 30 degrees up, 96 samples: means within 0.5% in each colour channel. At 4 samples the
  error against the long picture is 3.5% lower than at a share of 0.1.
- Grass at arm's length, the sun 20 degrees up, 8 frames of 8 samples, each launch with the same random numbers so that
  only the light through blades differs: on against off 0.9999, 0.9993 and 1.0005 (red, green, blue, each +-0.0004). All the light
  through blades is 0.1 to 0.2% of that picture. Two states in one launch draw different random numbers and read up to
  4.5% apart on the same scene: compare launch against launch.
- A mixed forest with grass, 8 frames of 8 samples, launch against launch: 0.9996, 0.9994 and 1.0001 (+-0.0003).
- 48 plants (24 kinds of PlantGenerator, fresh and with `leaf_wear` 1), the light in the middle of their shadows against
  the shaders' own: red, green and blue 0.98, 0.99 and 0.96 fresh, 0.86, 0.99 and 0.94 worn, once the test plants' own tone
  (mean 1 over a field, which one value leaves out) is divided out. Single kinds range from 0.65 to 1.2, and two with
  under 20 pixels of full shadow (cocksfoot, cattail) read up to 1.9 times, at 1 to 2% of the sunlight: not explained yet.
- Every shader stage compiles, the ones with thread reordering included.

### Herbs under snow, mud or after a fire

PlantGenerator's `fragment()` lets no light through where a herb is burnt, muddy or under snow; the material's mean still
does (up to 1.5 of 255 brighter on average, 10 in a 10 px block). So while one of those may lie on plants
(`_plants_may_be_covered()`: a fire's char map, `ground_plant_mud`, `snow_lies`), entries that take the vertex colour, the
herbs, tell no light and their rays run the shader at the share, as before this setting. GroundSurface3D and SnowCover3D
publish the two flags with their maps, so a summer scene that carries a SnowCover3D keeps the material's light.

- Counted, 134 herb materials: leaf shaders run a light ray with nothing on the plants 0, with a SnowCover3D without snow 0;
  with 20 mm of snow water 0.0445, snow maps set by hand 0.0564, fire 0.0341, mud 0.0341, and none of the leaves answered by
  the material in those four.
- Under snow, 16 samples a pixel, share 1: 0 of 884,736 pixels differ from the setting turned off (15,829 by more than 2
  before). With nothing on the plants the picture's difference is as it was.
- The state is one for the scene: one patch of snow in the square round the camera sends every herb to its shader. Herbs
  under the world tier's snow only, outside that square, keep the mean while the square itself is bare.
- Grass blades keep the material's light: they let 0.02 to 0.07 through.
