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
