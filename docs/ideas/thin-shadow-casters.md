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
- Rays that the ray generation shader casts itself (haze, ReSTIR's reconnections) draw for themselves as before.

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
