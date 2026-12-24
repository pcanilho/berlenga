# A pool of points on the emissive surfaces, drawn before the trace

`rendering/pathtracing/emissive_light_pool` (restart, on).

## Problem

`rendering/pathtracing/emissive_lights` sends one light ray from every shaded point to a random point on an emissive
surface. The draw picked an entry from up to 1,024 by its power at the camera, then read that surface's geometry entry, a
triangle's indices, its three positions, normals and texture coordinates, its material and its emission texture. Every
pixel lands on another surface, so none of it is in a cache, and all of that code sits in every closest hit shader.

RTX 4090, 1281x721, trace in ms, hair hidden, without the transparents' light grid (23 Dec 2026):

| | with `emissive_lights` | without |
| --- | --- | --- |
| A night street with a train | 8.3 | 6.1 |
| A roof above a city at night | 5.97 | about 4.5 |

That is the draw, its shadow ray and its shading together. How much of it is the draw is not known yet.

## What others do

- Capcom's RE Engine (Resident Evil Requiem and PRAGMATA, [GDC 2026](https://www.docswell.com/s/CAPCOM_RandD/5DM2NL-gdc2026-implementing-real-time-path-tracing-in-re-engine)):
  points on the emissive triangles are drawn each frame ahead of the path tracing and written to a buffer, because
  drawing them inside it is too expensive.
- [RTXDI](https://github.com/NVIDIA-RTX/RTXDI/blob/main/Doc/Integration.md): lights are drawn ahead into a buffer, and an
  optional second buffer holds the drawn lights' data, only to keep the first sampling pass's reads close together.

## Built

`emissive_pool.glsl`, a compute pass before the trace, draws 65,536 points (32 bytes each, 2 MB) and writes each one's
place, density over the surface, light and two normals at the end of the light grid buffer. A shaded point picks one
uniformly.

- Every triangle is a light of its own, picked by its radiance and area over its squared distance from the camera (see
  below), then a point on it uniformly. A bounce ray that hits the same surface is weighed against the same density.
- The random number is stratified over the pool: a triangle with probability p always has 65,536 p points, give or
  take one. Drawn independently, one of 1% would have 655 points give or take 25, and its light would flicker by 4%.
- Emission textures mapped in object space now use the surface's own transform. The closest hit used the shaded
  surface's.

## Triangles by the light they send

A surface used to be picked by its bounding box and its distance from the camera, then any of its triangles with equal
chances. On a mesh with uneven triangles most samples went to the smallest ones, and a long mesh was weighed by its
nearest end. A carriage's light strips joined into one mesh came out noisier, and darker once the denoiser and the
limits on bright samples had taken their part.

- [RTXDI](https://github.com/NVIDIA-RTX/RTXDI/blob/main/Doc/Integration.md) breaks emissive meshes into triangles in a
  compute pass (`PrepareLights`), each a light of its own with its power. [RTXPT](https://github.com/NVIDIA-RTX/RTXPT)
  lists emissive triangles as lights too, up to 2 million, and its newest version groups them into light LODs.
- Built: the pass before the trace weighs every triangle and sums the weights in groups of 256, three levels of them. A
  draw goes down the levels, 24 steps. Up to 2,097,152 triangles a frame, in up to 262,144 bins of consecutive ones; a
  draw in a bin of several goes through them. The weakest surfaces past that are found by bounce rays only.
- Both weigh a triangle by its flux alone. The squared distance from the camera under ours is an addition: they resample
  many candidates at each point, this pool draws once for the whole view.
- The weights are summed again each frame, because they follow the camera and moving surfaces.

`docs/bench/emissive_pool -- --joined`: 12 strips of 2 triangles and 24 caps of 200 in one mesh, 8 samples a pixel:

| | mean light (r, g, b) | noise of a frame | worst block's change between frames |
| --- | --- | --- | --- |
| any triangle | 0.06306, 0.05483, 0.04125 | 0.0412 | 16.0% |
| by the light it sends | 0.06349, 0.05511, 0.04139 | 0.0216 | 2.3% |
| the same, caps of 28,800 triangles (`--dense`) | 0.06347, 0.05509, 0.04137 | 0.0203 | 2.4% |
| the same, drawn at each hit | 0.06353, 0.05515, 0.04141 | 0.0217 | 2.6% |

The street below, whose meshes are even, keeps its light (within 0.03%) and its noise (0.172 against 0.169).

Not done: a texture's dark triangles are weighed as if lit, RTXDI averages the texture over each triangle.

## Checked

`docs/bench/emissive_pool`, a street lit only by textured windows, signs lit on both sides, tubes, lamps and boxes with
emission mapped in object space (first and second UV set), radiance cache off, lavapipe, 512 samples a pixel:

| | mean light (r, g, b) | noise of a frame of 8 samples | worst block's change between frames |
| --- | --- | --- | --- |
| drawn at each hit | 0.54789, 0.36719, 0.28561 | 0.2055 | 4.9% |
| pool | 0.54789, 0.36717, 0.28563 | 0.2055 | 4.5% |

The difference picture shows noise only. The 4090's times are still to come.

Next, if the noise asks for it: several candidates from the pool at each point, one kept by its unshadowed light
(resampled importance sampling, as RE Engine does), which is cheap now that a candidate is one record.
