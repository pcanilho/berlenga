# Smoke shadows from lamps

Issue #1185. The smoke shadow map of [smoke-shadows-six-way.md](smoke-shadows-six-way.md) serves the first directional
light. This one adds omni and spot lights, on Forward+ and Mobile, one light at a time by its own switch.

## What others ship (newest first)

- **007 First Light, IOI Glacier "Smolder"** (Mueller, SIGGRAPH 2026 Advances): local lights get small transmittance
  maps, 64 to 1k texels a side and 128 as a rule, that surfaces read with one bilinear sample and the zeroth moment
  first, to leave empty texels early. An omni light is one octahedral map written in one pass, which a ray march can do
  and drawn triangles can't: they would bend across its folds. It stores moments, since a Beer map is too even for smoke
  that shades itself.
- **Real-time importance deep shadow maps with hardware ray tracing** (Kern et al., Computer Graphics Forum 2025): deep
  maps traced where the picture needs them. Needs ray tracing hardware and a denoiser.
- **Unreal Engine 5, MegaLights** (current docs): heterogeneous volumes unsupported; translucency is lit from a froxel volume.
- **Dual paraboloid maps** (Brabec, Annen and Seidel 2002), Godot's own omni shadows: two halves of the sphere, each a
  square. Straight edges bend on them, so large triangles go wrong.

## Choice

**Stereographic halves.** The paraboloid map in use is the stereographic projection, and that projection turns every
circle on the sphere into a circle on the plane. A smoke particle is a ball, its outline from the lamp is a circle, so
one quad covers it exactly, wherever it lies: what is wrong for triangles is right for balls. For a particle at angle
`a` from the middle of the half with angular radius `b = asin(r / d)`, the disc spans `tan((a - b) / 2)` to
`tan((a + b) / 2)`. An omni light takes two tiles, ahead and behind; a spot light one, scaled by its cone, up to a half
angle of 75 degrees and two past it.

- Each texel works out its own ray and how near that passes the particle's centre, so both halves hold the same
  function and meet without a seam. Two guard texels past each half's edge keep the filter off the neighbour.
- A particle's shadow falls to nothing at its edge. A lamp inside a plume sees that edge right across the map, and the
  step the sun's splat leaves there (`exp(-2)`) showed as a line from the lamp.
- With the lamp inside a particle only the smoke on the ray's side counts.
- A particle smaller than a texel and a half is widened to that and thinned, so distant smoke doesn't flicker.

**One layer.** Texels are the sun's One Layer: optical depth, optical depth times depth, 1 - front (MAX blended), in
RGBA16F, with depth the distance over the light's range. Smolder's moments need 32-bit blending or rasterizer ordered
views for drawn particles, which phones lack.

**One atlas.** One row a lamp, two tiles a row, drawn in one pass: a phone loads and stores one small target. 128 texels
and four lamps are 1 MiB.

**Which lamps.** Lamps with `smoke_shadow_enabled` whose range reaches a caster, by energy times range over distance,
up to the project's `max_lamps`. A lamp holds its map until another weighs a quarter more. A change fades over half a
second; a lamp that comes into sight has its shadow at once. Each viewport chooses for its own camera.

**The scene shader** reads it in the omni and spot light functions, so the smoke shades itself by the same line. The
light's record carries the map in two fields only area lights used: a quaternion, and cone scale, row and fade. The code
is compiled in only with `max_lamps` above 0, so other projects' shaders stay as they are.

## Checks

`docs/bench/lamp_smoke_shadows --test` compares with the exact sum of the puffs along each pixel's ray, in a ball
round the lamp (both renderers, lavapipe):

| Case | RMSE of transmittance |
| --- | --- |
| Omni, surfaces behind the smoke, all six directions | 0.003 |
| Omni, inside a puff | 0.007 |
| Omni, surfaces in the middle of the smoke | 0.018 |
| Spot, cones of 25 to 110 degrees | 0.002 to 0.003 |

With no light asking, or `max_lamps` 0, the pictures are byte-identical to the engine without it.

## Limits

- No area lights, no volumetric fog, no vertex shading.
- The path tracer doesn't read it, as it doesn't read the sun's.
- Surfaces inside the smoke see an even layer, as with the sun's One Layer.
- On phones (29 Dec, two lamps, 2340x1080): the maps take 0.28 ms on a Galaxy S25 (0.14 a lamp; the aim was 0.2) and
  1.5 ms on a Galaxy A35 (0.75 a lamp). Reading them costs more there: the frame's GPU time goes from 6.0 to 6.4 ms on the
  S25 and from 32.7 to 42.2 ms on the A35, where every pixel of floor, wall and smoke reads both lamps' maps. Next, if a
  small phone needs it: read them per vertex for the smoke itself, which is several layers of pixels deep.
